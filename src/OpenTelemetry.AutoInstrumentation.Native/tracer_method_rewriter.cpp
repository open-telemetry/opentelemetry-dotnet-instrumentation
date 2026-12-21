/*
 * Copyright The OpenTelemetry Authors
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tracer_method_rewriter.h"
#include "tracer_handler_module_method.h"
#include "cor_profiler.h"
#include "il_rewriter_wrapper.h"
#include "integration.h"
#include "logger.h"
#include "stats.h"
#include "environment_variables_util.h"
#include "runtime_async.h"

namespace trace
{

/// <summary>
/// Rewrite the target method body with the calltarget implementation. (This is function is triggered by the ReJIT
/// handler) Resulting code structure:
///
/// - Add locals for TReturn (if non-void method), CallTargetState, CallTargetReturn/CallTargetReturn<TReturn>,
/// Exception
/// - Initialize locals
///
/// try
/// {
///   try
///   {
///     try
///     {
///       - Invoke BeginMethod with object instance (or null if static method) and original method arguments
///       - Store result into CallTargetState local
///     }
///     catch when exception is not OpenTelemetry.AutoInstrumentation.CallTarget.CallTargetBubbleUpException
///     {
///       - Invoke LogException(Exception)
///     }
///
///     - Execute original method instructions
///       * All RET instructions are replaced with a LEAVE_S. If non-void method, the value on the stack is first stored
///       in the TReturn local.
///   }
///   catch (Exception)
///   {
///     - Store exception into Exception local
///     - throw
///   }
/// }
/// finally
/// {
///   try
///   {
///     - Invoke EndMethod with object instance (or null if static method), TReturn local (if non-void method),
///     CallTargetState local, and Exception local
///     - Store result into CallTargetReturn/CallTargetReturn<TReturn> local
///     - If non-void method, store CallTargetReturn<TReturn>.GetReturnValue() into TReturn local
///   }
///   catch when exception is not OpenTelemetry.AutoInstrumentation.CallTarget.CallTargetBubbleUpException
///   {
///     - Invoke LogException(Exception)
///   }
/// }
///
/// - If non-void method, load TReturn local
/// - RET
/// </summary>
/// <param name="moduleHandler">Module ReJIT handler representation</param>
/// <param name="methodHandler">Method ReJIT handler representation</param>
/// <param name="pFunctionControl">Function control for the current ReJIT callback</param>
/// <returns>Result of the rewriting</returns>
HRESULT TracerMethodRewriter::Rewrite(RejitHandlerModule*          moduleHandler,
                                      RejitHandlerModuleMethod*    methodHandler,
                                      ICorProfilerFunctionControl* pFunctionControl,
                                      ICorProfilerInfo*            corProfilerInfo)
{
    /*  ===============================
        Current CallTarget Limitations:
        ===============================

        1. Static methods in a value type (struct) cannot be instrumented.
        2. Generic value types (structs) cannot be instrumented.
        3. Nested value types inside a generic parent type do not expose the type instance; the instance is null.
        4. Nested reference types inside a generic parent type expose the type instance as object.
        5. Methods in a generic type expose the instance as a non-generic base type or object.
    */

    if (methodHandler == nullptr)
    {
        Logger::Error("TracerMethodRewriter::Rewrite: methodHandler is null.");

        return S_FALSE;
    }

    auto tracerMethodHandler = static_cast<TracerRejitHandlerModuleMethod*>(methodHandler);

    if (tracerMethodHandler->GetIntegrationDefinition() == nullptr)
    {
        Logger::Warn("TracerMethodRewriter::Rewrite: IntegrationDefinition is missing for "
                     "MethodDef: ",
                     methodHandler->GetMethodDef());

        return S_FALSE;
    }

    auto _ = trace::Stats::Instance()->CallTargetRewriterCallbackMeasure();

    ModuleID        module_id       = moduleHandler->GetModuleId();
    ModuleMetadata& module_metadata = *moduleHandler->GetModuleMetadata();
    FunctionInfo*   caller          = methodHandler->GetFunctionInfo();
    TracerTokens*   tracerTokens =
        module_metadata.GetTracerTokens(m_corProfiler->GetBytecodeInstrumentationAssembly(), m_corProfiler->info_);
    mdToken                function_token         = caller->id;
    TypeSignature          retFuncArg             = caller->method_signature.GetReturnValue();
    TypeSignature          declaredRetFuncArg     = retFuncArg;
    const bool             isRuntimeAsync         = IsMiAsync(caller->method_impl_flags);
    IntegrationDefinition* integration_definition = tracerMethodHandler->GetIntegrationDefinition();
    bool                   is_integration_method =
        integration_definition->target_method.type.assembly.name != tracemethodintegration_assemblyname;
    bool ignoreByRefInstrumentation = !is_integration_method;

    // Runtime-async methods declare Task/ValueTask, but their bodies return the unwrapped result.
    // Keep both views together here: the effective type drives the rewritten IL, while the
    // declared type is passed to the managed handler so integrations keep their existing shape.
    if (isRuntimeAsync)
    {
        if (!m_corProfiler->call_target_runtime_async_methods_available)
        {
            Logger::Warn("*** CallTarget_RewriterCallback() skipping method: the loaded managed profiler has no "
                         "required CallTargetInvoker runtime-async methods, so runtime-async methods cannot be "
                         "instrumented. "
                         "token=",
                         function_token, " caller_name=", caller->type.name, ".", caller->name, "()");
            return S_FALSE;
        }

        TypeSignature effectiveRetFuncArg{};
        if (!TryGetRuntimeAsyncEffectiveReturnType(retFuncArg, module_metadata.metadata_import, effectiveRetFuncArg))
        {
            Logger::Error("*** CallTarget_RewriterCallback() skipping method: unsupported runtime-async return type. "
                          "token=",
                          function_token, " caller_name=", caller->type.name, ".", caller->name,
                          "() Signature=", caller->method_signature.str());
            return S_FALSE;
        }

        retFuncArg = effectiveRetFuncArg;
    }

    const auto [retFuncElementType, retTypeFlags] = retFuncArg.GetElementTypeAndFlags();
    bool isVoid                                   = (retTypeFlags & TypeFlagVoid) > 0;
    bool isStatic = !(caller->method_signature.CallingConvention() & IMAGE_CEE_CS_CALLCONV_HASTHIS);

    if (isRuntimeAsync && !isStatic && caller->type.valueType &&
        !tracerTokens->IsRuntimeAsyncValueTypeInstanceMethod(caller))
    {
        // Generic struct instances still cannot be represented safely in the injected local signature.
        Logger::Warn("*** CallTarget_RewriterCallback() skipping method: runtime-async instance methods in a "
                     "ValueType cannot be instrumented. token=",
                     function_token, " caller_name=", caller->type.name, ".", caller->name, "()");
        return S_FALSE;
    }

    std::vector<trace::TypeSignature> methodArguments = caller->method_signature.GetMethodArguments();
    std::vector<trace::TypeSignature> traceAnnotationArguments;
    COR_SIGNATURE                     runtimeMethodHandleBuffer[10];
    COR_SIGNATURE                     runtimeTypeHandleBuffer[10];
    int                               numArgs    = caller->method_signature.NumberOfArguments();
    auto                              metaEmit   = module_metadata.metadata_emit;
    auto                              metaImport = module_metadata.metadata_import;

    // *** Get reference to the integration type
    mdTypeRef integration_type_ref = mdTypeRefNil;
    if (!m_corProfiler->GetIntegrationTypeRef(module_metadata, module_id, *integration_definition,
                                              integration_type_ref))
    {
        Logger::Warn("*** CallTarget_RewriterCallback() skipping method: Integration Type Ref cannot be found for ",
                     " token=", function_token, " caller_name=", caller->type.name, ".", caller->name, "()");
        return S_FALSE;
    }

    if (Logger::IsDebugEnabled())
    {
        Logger::Debug("*** CallTarget_RewriterCallback() Start: ", caller->type.name, ".", caller->name,
                      "() [IsVoid=", isVoid, ", IsStatic=", isStatic, ", IsRuntimeAsync=", isRuntimeAsync,
                      ", IntegrationType=", integration_definition->integration_type.name, ", Arguments=", numArgs,
                      "]");
    }

    // First we check if the managed profiler has not been loaded yet
    if (!m_corProfiler->ProfilerAssemblyIsLoadedIntoAppDomain(module_metadata.app_domain_id))
    {
        Logger::Warn(
            "*** CallTarget_RewriterCallback() skipping method: Method replacement found but the managed profiler has "
            "not yet been loaded into AppDomain with id=",
            module_metadata.app_domain_id, " token=", function_token, " caller_name=", caller->type.name, ".",
            caller->name, "()");
        return S_FALSE;
    }

    // *** Create rewriter
    ILRewriter rewriter(corProfilerInfo, pFunctionControl, module_id, function_token);
    bool       modified = false;
    auto       hr       = rewriter.Import();
    if (FAILED(hr))
    {
        Logger::Warn("*** CallTarget_RewriterCallback(): Call to ILRewriter.Import() failed for ", module_id, " ",
                     function_token);
        return S_FALSE;
    }

    // *** Store the original il code text if the dump_il option is enabled.
    std::string original_code;
    if (IsDumpILRewriteEnabled())
    {
        original_code = m_corProfiler->GetILCodes("*** CallTarget_RewriterCallback(): Original Code: ", &rewriter,
                                                  *caller, module_metadata.metadata_import);
    }

    // *** Create the rewriter wrapper helper
    ILRewriterWrapper reWriterWrapper(&rewriter);
    reWriterWrapper.SetILPosition(rewriter.GetILList()->m_pNext);

    // *** Modify the Local Var Signature of the method and initialize the new local vars
    ULONG              callTargetStateIndex  = static_cast<ULONG>(ULONG_MAX);
    ULONG              exceptionIndex        = static_cast<ULONG>(ULONG_MAX);
    ULONG              callTargetReturnIndex = static_cast<ULONG>(ULONG_MAX);
    ULONG              returnValueIndex      = static_cast<ULONG>(ULONG_MAX);
    ULONG              valueTypeIndex        = static_cast<ULONG>(ULONG_MAX);
    std::vector<ULONG> additionalLocalIndices(tracerTokens->GetAdditionalLocalsCount(methodArguments));
    mdToken            callTargetStateToken  = mdTokenNil;
    mdToken            exceptionToken        = mdTokenNil;
    mdToken            callTargetReturnToken = mdTokenNil;
    ILInstr*           firstInstruction      = nullptr;
    auto               returnType            = retFuncArg;
    hr = tracerTokens->ModifyLocalSigAndInitialize(&reWriterWrapper, &returnType, &methodArguments, caller,
                                                   &valueTypeIndex, &callTargetStateIndex, &exceptionIndex,
                                                   &callTargetReturnIndex, &returnValueIndex, &callTargetStateToken,
                                                   &exceptionToken, &callTargetReturnToken, &firstInstruction,
                                                   additionalLocalIndices);
    if (FAILED(hr))
    {
        // Signature/local modification failed (e.g. the method's signature is too large to
        // instrument safely). Abort before committing any IL so the method is left unmodified
        // rather than producing an inconsistent method body.
        Logger::Warn("*** CallTarget_RewriterCallback(): ModifyLocalSigAndInitialize() failed with hr=", hr,
                     ", skipping instrumentation for ", caller->type.name, ".", caller->name, "()");
        return S_FALSE;
    }

    ULONG      beginMethodExceptionIndex = additionalLocalIndices[0];
    ULONG      endMethodExceptionIndex   = additionalLocalIndices[1];
    const auto refStructIndexes          = additionalLocalIndices.data() + 2;

    // ***
    // BEGIN METHOD PART
    // ***

    if (isRuntimeAsync)
    {
        // Initialize the runtime-async end handler before BeginMethod. An integration whose async callback returns
        // Task cannot be completed synchronously at the end of a runtime-async body, so it must be disabled before
        // its begin callback can create state that would never be completed.
        ILInstr*             ensureCallbacksSupportedInstruction;
        const TypeSignature* returnArgument = isVoid ? nullptr : &retFuncArg;
        hr = tracerTokens->WriteEnsureRuntimeAsyncCallbacksSupported(&reWriterWrapper, integration_type_ref,
                                                                     &caller->type, returnArgument, &declaredRetFuncArg,
                                                                     &ensureCallbacksSupportedInstruction);
        if (FAILED(hr))
        {
            return S_FALSE;
        }
    }

    // *** Load instance into the stack (if not static)
    if (isStatic)
    {
        if (caller->type.valueType)
        {
            // Static methods in a ValueType can't be instrumented.
            // In the future this can be supported by adding a local for the valuetype and initialize it to the default
            // value. After the signature modification we need to emit the following IL to initialize and load into the
            // stack.
            //    ldloca.s [localIndex]
            //    initobj [valueType]
            //    ldloc.s [localIndex]
            Logger::Warn("*** CallTarget_RewriterCallback(): Static methods in a ValueType cannot be instrumented. ");
            return S_FALSE;
        }
        reWriterWrapper.LoadNull();
    }
    else
    {
        bool    callerTypeIsValueType = caller->type.valueType;
        mdToken callerTypeToken       = tracerTokens->GetCurrentTypeRef(&caller->type, callerTypeIsValueType);
        if (callerTypeToken == mdTokenNil)
        {
            reWriterWrapper.LoadNull();
        }
        else
        {
            reWriterWrapper.LoadArgument(0);
            if (caller->type.valueType)
            {
                if (caller->type.type_spec != mdTypeSpecNil)
                {
                    reWriterWrapper.LoadObj(caller->type.type_spec);
                }
                else if (!caller->type.isGeneric)
                {
                    reWriterWrapper.LoadObj(caller->type.id);
                }
                else
                {
                    // Generic struct instrumentation is not supported
                    // IMetaDataImport::GetMemberProps and IMetaDataImport::GetMemberRefProps returns
                    // The parent token as mdTypeDef and not as a mdTypeSpec
                    // that's because the method definition is stored in the mdTypeDef
                    // The problem is that we don't have the exact Spec of that generic
                    // We can't emit LoadObj or Box because that would result in an invalid IL.
                    // This problem doesn't occur on a class type because we can always relay in the
                    // object type.
                    return S_FALSE;
                }

                if (tracerTokens->IsRuntimeAsyncValueTypeInstanceMethod(caller))
                {
                    // Keep a copy of `this`; a byref does not survive suspension.
                    reWriterWrapper.StLocal(valueTypeIndex);
                    reWriterWrapper.LoadLocal(valueTypeIndex);
                }
            }
        }
    }

    // *** Load the method arguments to the stack
    if (is_integration_method)
    {
        int structRefCount = 0;
        if (numArgs < FASTPATH_COUNT)
        {
            // Load the arguments directly (FastPath)
            for (int i = 0; i < numArgs; i++)
            {
                const auto [elementType, argTypeFlags] = methodArguments[i].GetElementTypeAndFlags();
                if (m_corProfiler->enable_by_ref_instrumentation)
                {
                    if (argTypeFlags & TypeFlagByRef)
                    {
                        reWriterWrapper.LoadArgument(i + (isStatic ? 0 : 1));
                    }
                    else
                    {
                        reWriterWrapper.LoadArgumentRef(i + (isStatic ? 0 : 1));
                    }
                    bool isByRefLike = false;
                    if (SUCCEEDED(IsTypeByRefLike(m_corProfiler->info_, module_metadata, methodArguments[i],
                                                  tracerTokens->GetCorLibAssemblyRef(), isByRefLike)) &&
                        isByRefLike)
                    {
                        const auto argumentToken =
                            methodArguments[i].GetTypeTok(metaEmit, tracerTokens->GetCorLibAssemblyRef());
                        IfFailRet(tracerTokens->WriteRefStructCall(&reWriterWrapper, argumentToken,
                                                                   refStructIndexes[structRefCount++]));
                    }
                }
                else
                {
                    reWriterWrapper.LoadArgument(i + (isStatic ? 0 : 1));
                    if (argTypeFlags & TypeFlagByRef)
                    {
                        Logger::Warn("*** CallTarget_RewriterCallback(): Methods with ref parameters "
                                     "cannot be instrumented. ");
                        return S_FALSE;
                    }
                }
            }
        }
        else
        {
            // Load the arguments inside an object array (SlowPath)
            reWriterWrapper.CreateArray(tracerTokens->GetObjectTypeRef(), numArgs);
            for (int i = 0; i < numArgs; i++)
            {
                reWriterWrapper.BeginLoadValueIntoArray(i);
                reWriterWrapper.LoadArgument(i + (isStatic ? 0 : 1));
                const auto [elementType, argTypeFlags] = methodArguments[i].GetElementTypeAndFlags();
                if (argTypeFlags & TypeFlagByRef || argTypeFlags & TypeFlagPinnedType)
                {
                    Logger::Warn("*** CallTarget_RewriterCallback(): Methods with ref parameters or pinned locals "
                                 "cannot be instrumented. ");
                    return S_FALSE;
                }
                if (argTypeFlags & TypeFlagBoxedType)
                {
                    const auto& tok = methodArguments[i].GetTypeTok(metaEmit, tracerTokens->GetCorLibAssemblyRef());
                    if (tok == mdTokenNil)
                    {
                        return S_FALSE;
                    }
                    reWriterWrapper.Box(tok);
                }
                reWriterWrapper.EndLoadValueIntoArray();
            }
        }
    }
    else
    {
        // Load the methodDef token to produce a RuntimeMethodHandle on the stack
        reWriterWrapper.LoadToken(caller->id);

        runtimeMethodHandleBuffer[0] = ELEMENT_TYPE_VALUETYPE;
        ULONG runtimeMethodHandleTokenLength =
            CorSigCompressToken(tracerTokens->GetRuntimeMethodHandleTypeRef(), &runtimeMethodHandleBuffer[1]);

        // Load the typeDef token to produce a RuntimeTypeHandle on the stack
        reWriterWrapper.LoadToken(caller->type.id);

        runtimeTypeHandleBuffer[0] = ELEMENT_TYPE_VALUETYPE;
        ULONG runtimeTypeHandleTokenLength =
            CorSigCompressToken(tracerTokens->GetRuntimeTypeHandleTypeRef(), &runtimeTypeHandleBuffer[1]);

        // Replace method arguments with one RuntimeMethodHandle argument and one RuntimeTypeHandle argument
        trace::TypeSignature runtimeMethodHandleArgument{};
        runtimeMethodHandleArgument.pbBase = runtimeMethodHandleBuffer;
        runtimeMethodHandleArgument.length = runtimeMethodHandleTokenLength + 1;
        runtimeMethodHandleArgument.offset = 0;
        traceAnnotationArguments.push_back(runtimeMethodHandleArgument);

        trace::TypeSignature runtimeTypeHandleArgument{};
        runtimeTypeHandleArgument.pbBase = runtimeTypeHandleBuffer;
        runtimeTypeHandleArgument.length = runtimeTypeHandleTokenLength + 1;
        runtimeTypeHandleArgument.offset = 0;
        traceAnnotationArguments.push_back(runtimeTypeHandleArgument);

        methodArguments = traceAnnotationArguments;
    }

    // *** Emit BeginMethod call
    if (Logger::IsDebugEnabled())
    {
        Logger::Debug("Caller Type.Id: ", HexStr(&caller->type.id, sizeof(mdToken)));
        Logger::Debug("Caller Type.IsGeneric: ", caller->type.isGeneric);
        Logger::Debug("Caller Type.IsValid: ", caller->type.IsValid());
        Logger::Debug("Caller Type.Name: ", caller->type.name);
        Logger::Debug("Caller Type.TokenType: ", caller->type.token_type);
        Logger::Debug("Caller Type.Spec: ", HexStr(&caller->type.type_spec, sizeof(mdTypeSpec)));
        Logger::Debug("Caller Type.ValueType: ", caller->type.valueType);
        //
        if (caller->type.extend_from != nullptr)
        {
            Logger::Debug("Caller Type Extend From.Id: ", HexStr(&caller->type.extend_from->id, sizeof(mdToken)));
            Logger::Debug("Caller Type Extend From.IsGeneric: ", caller->type.extend_from->isGeneric);
            Logger::Debug("Caller Type Extend From.IsValid: ", caller->type.extend_from->IsValid());
            Logger::Debug("Caller Type Extend From.Name: ", caller->type.extend_from->name);
            Logger::Debug("Caller Type Extend From.TokenType: ", caller->type.extend_from->token_type);
            Logger::Debug("Caller Type Extend From.Spec: ",
                          HexStr(&caller->type.extend_from->type_spec, sizeof(mdTypeSpec)));
            Logger::Debug("Caller Type Extend From.ValueType: ", caller->type.extend_from->valueType);
        }
        //
        if (caller->type.parent_type != nullptr)
        {
            Logger::Debug("Caller ParentType.Id: ", HexStr(&caller->type.parent_type->id, sizeof(mdToken)));
            Logger::Debug("Caller ParentType.IsGeneric: ", caller->type.parent_type->isGeneric);
            Logger::Debug("Caller ParentType.IsValid: ", caller->type.parent_type->IsValid());
            Logger::Debug("Caller ParentType.Name: ", caller->type.parent_type->name);
            Logger::Debug("Caller ParentType.TokenType: ", caller->type.parent_type->token_type);
            Logger::Debug("Caller ParentType.Spec: ", HexStr(&caller->type.parent_type->type_spec, sizeof(mdTypeSpec)));
            Logger::Debug("Caller ParentType.ValueType: ", caller->type.parent_type->valueType);
        }
    }

    ILInstr* beginCallInstruction;
    hr = tracerTokens->WriteBeginMethod(&reWriterWrapper, integration_type_ref, &caller->type, methodArguments,
                                        ignoreByRefInstrumentation, &beginCallInstruction);
    if (FAILED(hr))
    {
        // Error message is written to the log in WriteBeginMethod.
        return S_FALSE;
    }
    reWriterWrapper.StLocal(callTargetStateIndex);
    ILInstr* pStateLeaveToBeginOriginalMethodInstr = reWriterWrapper.CreateInstr(CEE_LEAVE_S);

    // *** BeginMethod exception filter
    ILInstr*   beginMethodFilter          = nullptr;
    ILInstr*   beginMethodCatchFirstInstr = nullptr;
    const auto bubbleup_exception_typeref = tracerTokens->GetBubbleUpExceptionTypeRef();
    if (m_corProfiler->call_target_bubble_up_exception_available && bubbleup_exception_typeref != mdTypeRefNil)
    {
        beginMethodFilter =
            CreateFilterForException(&reWriterWrapper, tracerTokens->GetExceptionTypeRef(),
                                     tracerTokens->GetBubbleUpExceptionTypeRef(),
                                     tracerTokens->GetBubbleUpExceptionFunctionDef(), beginMethodExceptionIndex);
        Logger::Debug("Creating filter for CallTargetBubbleUpException (BeginMethod).");
        beginMethodCatchFirstInstr = reWriterWrapper.Pop();
        reWriterWrapper.LoadLocal(beginMethodExceptionIndex);
    }

    // *** BeginMethod call catch
    tracerTokens->WriteLogException(&reWriterWrapper, integration_type_ref, &caller->type, &beginMethodCatchFirstInstr);
    ILInstr* beginMethodCatchLeaveInstr = reWriterWrapper.CreateInstr(CEE_LEAVE_S);

    // *** BeginMethod exception handling clause
    EHClause beginMethodExClause{};
    if (beginMethodFilter != nullptr)
    {
        beginMethodExClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_FILTER;
        beginMethodExClause.m_pTryBegin     = firstInstruction;
        beginMethodExClause.m_pTryEnd       = beginMethodFilter;
        beginMethodExClause.m_pHandlerBegin = beginMethodCatchFirstInstr;
        beginMethodExClause.m_pHandlerEnd   = beginMethodCatchLeaveInstr;
        beginMethodExClause.m_pFilter       = beginMethodFilter;
    }
    else
    {
        beginMethodExClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_NONE;
        beginMethodExClause.m_pTryBegin     = firstInstruction;
        beginMethodExClause.m_pTryEnd       = beginMethodCatchFirstInstr;
        beginMethodExClause.m_pHandlerBegin = beginMethodCatchFirstInstr;
        beginMethodExClause.m_pHandlerEnd   = beginMethodCatchLeaveInstr;
        beginMethodExClause.m_ClassToken    = tracerTokens->GetExceptionTypeRef();
    }

    // ***
    // METHOD EXECUTION
    // ***
    ILInstr* beginOriginalMethodInstr                = reWriterWrapper.GetCurrentILInstr();
    pStateLeaveToBeginOriginalMethodInstr->m_pTarget = beginOriginalMethodInstr;
    beginMethodCatchLeaveInstr->m_pTarget            = beginOriginalMethodInstr;

    // ***
    // ENDING OF THE METHOD EXECUTION
    // ***

    // *** Create return instruction and insert it at the end
    ILInstr* methodReturnInstr  = rewriter.NewILInstr();
    methodReturnInstr->m_opcode = CEE_RET;
    rewriter.InsertAfter(rewriter.GetILList()->m_pPrev, methodReturnInstr);
    reWriterWrapper.SetILPosition(methodReturnInstr);

    // ***
    // EXCEPTION CATCH
    // ***
    ILInstr* startExceptionCatch = reWriterWrapper.StLocal(exceptionIndex);
    reWriterWrapper.SetILPosition(methodReturnInstr);
    ILInstr* rethrowInstr = reWriterWrapper.Rethrow();

    // ***
    // EXCEPTION FINALLY / END METHOD PART
    // ***
    ILInstr* endMethodTryStartInstr;

    // *** Load instance into the stack (if not static)
    if (isStatic)
    {
        if (caller->type.valueType)
        {
            // Static methods in a ValueType can't be instrumented.
            // In the future this can be supported by adding a local for the valuetype
            // and initialize it to the default value. After the signature
            // modification we need to emit the following IL to initialize and load
            // into the stack.
            //    ldloca.s [localIndex]
            //    initobj [valueType]
            //    ldloc.s [localIndex]
            Logger::Warn("CallTarget_RewriterCallback: Static methods in a ValueType cannot "
                         "be instrumented. ");
            return S_FALSE;
        }
        endMethodTryStartInstr = reWriterWrapper.LoadNull();
    }
    else
    {
        bool    callerTypeIsValueType = caller->type.valueType;
        mdToken callerTypeToken       = tracerTokens->GetCurrentTypeRef(&caller->type, callerTypeIsValueType);
        if (callerTypeToken == mdTokenNil)
        {
            endMethodTryStartInstr = reWriterWrapper.LoadNull();
        }
        else if (tracerTokens->IsRuntimeAsyncValueTypeInstanceMethod(caller))
        {
            // Use the prologue's copy instead of reloading the byref `this` after an await.
            endMethodTryStartInstr = reWriterWrapper.LoadLocal(valueTypeIndex);
        }
        else
        {
            endMethodTryStartInstr = reWriterWrapper.LoadArgument(0);
            if (caller->type.valueType)
            {
                if (caller->type.type_spec != mdTypeSpecNil)
                {
                    reWriterWrapper.LoadObj(caller->type.type_spec);
                }
                else if (!caller->type.isGeneric)
                {
                    reWriterWrapper.LoadObj(caller->type.id);
                }
                else
                {
                    // Generic struct instrumentation is not supported
                    // IMetaDataImport::GetMemberProps and IMetaDataImport::GetMemberRefProps returns
                    // The parent token as mdTypeDef and not as a mdTypeSpec
                    // that's because the method definition is stored in the mdTypeDef
                    // The problem is that we don't have the exact Spec of that generic
                    // We can't emit LoadObj or Box because that would result in an invalid IL.
                    // This problem doesn't occur on a class type because we can always relay in the
                    // object type.
                    return S_FALSE;
                }
            }
        }
    }

    // *** Load the return value is is not void
    if (!isVoid)
    {
        reWriterWrapper.LoadLocal(returnValueIndex);
    }

    reWriterWrapper.LoadLocal(exceptionIndex);
    if (m_corProfiler->enable_calltarget_state_by_ref)
    {
        reWriterWrapper.LoadLocalAddress(callTargetStateIndex);
    }
    else
    {
        reWriterWrapper.LoadLocal(callTargetStateIndex);
    }

    ILInstr*             endMethodCallInstr;
    const TypeSignature* declaredRuntimeAsyncReturn = isRuntimeAsync ? &declaredRetFuncArg : nullptr;
    if (isVoid)
    {
        hr = tracerTokens->WriteEndVoidReturnMemberRef(&reWriterWrapper, integration_type_ref, &caller->type,
                                                       &endMethodCallInstr, declaredRuntimeAsyncReturn);
    }
    else
    {
        hr = tracerTokens->WriteEndReturnMemberRef(&reWriterWrapper, integration_type_ref, &caller->type, &retFuncArg,
                                                   &endMethodCallInstr, declaredRuntimeAsyncReturn);
    }
    if (FAILED(hr))
    {
        return S_FALSE;
    }
    reWriterWrapper.StLocal(callTargetReturnIndex);

    if (!isVoid)
    {
        ILInstr* callTargetReturnGetReturnInstr;
        reWriterWrapper.LoadLocalAddress(callTargetReturnIndex);
        tracerTokens->WriteCallTargetReturnGetReturnValue(&reWriterWrapper, callTargetReturnToken,
                                                          &callTargetReturnGetReturnInstr);
        reWriterWrapper.StLocal(returnValueIndex);
    }

    ILInstr* endMethodTryLeave = reWriterWrapper.CreateInstr(CEE_LEAVE_S);

    // *** EndMethod exception filter
    ILInstr* endMethodFilter          = nullptr;
    ILInstr* endMethodCatchFirstInstr = nullptr;
    if (m_corProfiler->call_target_bubble_up_exception_available && bubbleup_exception_typeref != mdTypeRefNil)
    {
        endMethodFilter =
            CreateFilterForException(&reWriterWrapper, tracerTokens->GetExceptionTypeRef(),
                                     tracerTokens->GetBubbleUpExceptionTypeRef(),
                                     tracerTokens->GetBubbleUpExceptionFunctionDef(), endMethodExceptionIndex);
        Logger::Debug("Creating filter for CallTargetBubbleUpException (EndMethod).");
        endMethodCatchFirstInstr = reWriterWrapper.Pop();
        reWriterWrapper.LoadLocal(endMethodExceptionIndex);
    }

    // *** EndMethod call catch
    tracerTokens->WriteLogException(&reWriterWrapper, integration_type_ref, &caller->type, &endMethodCatchFirstInstr);
    ILInstr* endMethodCatchLeaveInstr = reWriterWrapper.CreateInstr(CEE_LEAVE_S);

    // *** EndMethod exception handling clause
    EHClause endMethodExClause{};
    if (endMethodFilter != nullptr)
    {
        endMethodExClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_FILTER;
        endMethodExClause.m_pTryBegin     = endMethodTryStartInstr;
        endMethodExClause.m_pTryEnd       = endMethodFilter;
        endMethodExClause.m_pHandlerBegin = endMethodCatchFirstInstr;
        endMethodExClause.m_pHandlerEnd   = endMethodCatchLeaveInstr;
        endMethodExClause.m_pFilter       = endMethodFilter;
    }
    else
    {
        endMethodExClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_NONE;
        endMethodExClause.m_pTryBegin     = endMethodTryStartInstr;
        endMethodExClause.m_pTryEnd       = endMethodCatchFirstInstr;
        endMethodExClause.m_pHandlerBegin = endMethodCatchFirstInstr;
        endMethodExClause.m_pHandlerEnd   = endMethodCatchLeaveInstr;
        endMethodExClause.m_ClassToken    = tracerTokens->GetExceptionTypeRef();
    }

    // *** EndMethod leave to finally
    ILInstr* endFinallyInstr            = reWriterWrapper.EndFinally();
    endMethodTryLeave->m_pTarget        = endFinallyInstr;
    endMethodCatchLeaveInstr->m_pTarget = endFinallyInstr;

    // ***
    // METHOD RETURN
    // ***

    // Load the current return value from the local var
    if (!isVoid)
    {
        reWriterWrapper.LoadLocal(returnValueIndex);
    }

    // Changes all returns to a LEAVE.S
    for (ILInstr* pInstr = rewriter.GetILList()->m_pNext; pInstr != rewriter.GetILList(); pInstr = pInstr->m_pNext)
    {
        switch (pInstr->m_opcode)
        {
            case CEE_RET:
            {
                if (pInstr != methodReturnInstr)
                {
                    if (isVoid)
                    {
                        pInstr->m_opcode  = CEE_LEAVE_S;
                        pInstr->m_pTarget = endFinallyInstr->m_pNext;
                    }
                    else
                    {
                        pInstr->m_opcode = CEE_STLOC;
                        pInstr->m_Arg16  = static_cast<INT16>(returnValueIndex);
                        if (pInstr->m_Arg16 < 0)
                        {
                            // We check if the conversion returned negative numbers.
                            Logger::Error("The local variable index for the return value ('returnValueIndex') cannot "
                                          "be lower than zero.");
                            return S_FALSE;
                        }

                        ILInstr* leaveInstr   = rewriter.NewILInstr();
                        leaveInstr->m_opcode  = CEE_LEAVE_S;
                        leaveInstr->m_pTarget = endFinallyInstr->m_pNext;
                        rewriter.InsertAfter(pInstr, leaveInstr);
                    }
                }
                break;
            }
            default:
                break;
        }
    }

    // Exception handling clauses
    EHClause exClause{};
    exClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_NONE;
    exClause.m_pTryBegin     = firstInstruction;
    exClause.m_pTryEnd       = startExceptionCatch;
    exClause.m_pHandlerBegin = startExceptionCatch;
    exClause.m_pHandlerEnd   = rethrowInstr;
    exClause.m_ClassToken    = tracerTokens->GetExceptionTypeRef();

    EHClause finallyClause{};
    finallyClause.m_Flags         = COR_ILEXCEPTION_CLAUSE_FINALLY;
    finallyClause.m_pTryBegin     = firstInstruction;
    finallyClause.m_pTryEnd       = rethrowInstr->m_pNext;
    finallyClause.m_pHandlerBegin = rethrowInstr->m_pNext;
    finallyClause.m_pHandlerEnd   = endFinallyInstr;

    // ***
    // Update and Add exception clauses
    // ***
    auto ehCount      = rewriter.GetEHCount();
    auto ehPointer    = rewriter.GetEHPointer();
    auto newEHClauses = new EHClause[ehCount + 4];
    for (unsigned i = 0; i < ehCount; i++)
    {
        newEHClauses[i] = ehPointer[i];
    }

    // *** Add the new EH clauses
    ehCount += 4;
    newEHClauses[ehCount - 4] = beginMethodExClause;
    newEHClauses[ehCount - 3] = endMethodExClause;
    newEHClauses[ehCount - 2] = exClause;
    newEHClauses[ehCount - 1] = finallyClause;
    rewriter.SetEHClause(newEHClauses, ehCount);

    if (IsDumpILRewriteEnabled())
    {
        Logger::Info(original_code);
        Logger::Info(m_corProfiler->GetILCodes("*** Rewriter(): Modified Code: ", &rewriter, *caller,
                                               module_metadata.metadata_import));
    }

    hr = rewriter.Export();

    if (FAILED(hr))
    {
        Logger::Warn("*** CallTarget_RewriterCallback(): Call to ILRewriter.Export() failed for "
                     "ModuleID=",
                     module_id, " ", function_token);
        return S_FALSE;
    }

    Logger::Info("*** CallTarget_RewriterCallback() Finished: ", caller->type.name, ".", caller->name,
                 "() [IsVoid=", isVoid, ", IsStatic=", isStatic, ", IsRuntimeAsync=", isRuntimeAsync,
                 ", IntegrationType=", integration_definition->integration_type.name, ", Arguments=", numArgs, "]");
    return S_OK;
}

ILInstr* TracerMethodRewriter::CreateFilterForException(ILRewriterWrapper* rewriter,
                                                        mdTypeRef          exceptionTypeRef,
                                                        mdTypeRef          bubbleUpExceptionTypeRef,
                                                        mdMemberRef        containsCallTargetBubbleUpException,
                                                        ULONG              exceptionValueIndex)
{
    ILInstr* filter = rewriter->CreateInstr(CEE_ISINST);
    filter->m_Arg32 = exceptionTypeRef;
    rewriter->CreateInstr(CEE_DUP);
    ILInstr* isException = rewriter->CreateInstr(CEE_BRTRUE_S);
    rewriter->CreateInstr(CEE_POP);
    rewriter->LoadInt32(0);
    ILInstr* endNotException = rewriter->CreateInstr(CEE_BR_S);

    ILInstr* storeException = rewriter->StLocal(exceptionValueIndex);
    isException->m_pTarget  = storeException;
    rewriter->LoadLocal(exceptionValueIndex);
    if (m_corProfiler->call_target_bubble_up_exception_function_available &&
        containsCallTargetBubbleUpException != mdMemberRefNil)
    {
        rewriter->CallMember(containsCallTargetBubbleUpException, false);
    }
    else
    {
        ILInstr* testBubbleUp = rewriter->CreateInstr(CEE_ISINST);
        testBubbleUp->m_Arg32 = bubbleUpExceptionTypeRef;
        rewriter->LoadNull();
        rewriter->CreateInstr(CEE_CGT_UN);
    }
    rewriter->LoadInt32(0);
    rewriter->CreateInstr(CEE_CEQ);
    rewriter->LoadInt32(0);
    rewriter->CreateInstr(CEE_CGT_UN);
    ILInstr* endFilter         = rewriter->CreateInstr(CEE_ENDFILTER);
    endNotException->m_pTarget = endFilter;
    return filter;
}

} // namespace trace
