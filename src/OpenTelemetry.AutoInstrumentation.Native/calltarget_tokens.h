/*
 * Copyright The OpenTelemetry Authors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef OTEL_CLR_PROFILER_CALLTARGET_TOKENS_H_
#define OTEL_CLR_PROFILER_CALLTARGET_TOKENS_H_

#include <corhlpr.h>

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "clr_helpers.h"
#include "com_ptr.h"
#include "il_rewriter.h"
#include "integration.h"
#include "string_utils.h" // NOLINT

namespace trace
{

/// <summary>
/// Class to control all the token references of the module where the calltarget will be called.
/// Also provides useful helpers for the rewriting process
/// </summary>
class CallTargetTokens
{
private:
    ModuleMetadata* module_metadata_ptr = nullptr;
    const WSTRING   bytecode_instrumentation_name;

    // CorLib tokens
    std::atomic<mdAssemblyRef> corLibAssemblyRef{mdAssemblyRefNil};
    std::atomic<mdTypeRef> objectTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> typeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> runtimeTypeHandleRef{mdTypeRefNil};
    std::atomic<mdToken> getTypeFromHandleToken{mdTokenNil};
    std::atomic<mdTypeRef> runtimeMethodHandleRef{mdTypeRefNil};

    std::atomic<mdMemberRef> callTargetStateTypeGetDefault{mdMemberRefNil};
    std::atomic<mdMemberRef> callTargetReturnVoidTypeGetDefault{mdMemberRefNil};
    std::atomic<mdMemberRef> getDefaultMemberRef{mdMemberRefNil};

    HRESULT EnsureCorLibTokens();
    mdTypeRef GetTargetStateTypeRef();
    mdTypeRef GetTargetVoidReturnTypeRef();
    mdMemberRef GetCallTargetStateDefaultMemberRef();
    mdMemberRef GetCallTargetReturnVoidDefaultMemberRef();
    mdMemberRef GetCallTargetReturnValueDefaultMemberRef(mdTypeSpec callTargetReturnTypeSpec);
    mdMethodSpec GetCallTargetDefaultValueMethodSpec(const TypeSignature* methodArgument);

    HRESULT ModifyLocalSig(ILRewriter*                       reWriter,
                           TypeSignature*                    methodReturnValue,
                           const std::vector<TypeSignature>* methodTypeArguments,
                           FunctionInfo*                     caller,
                           ULONG*                            valueTypeIndex,
                           ULONG*                            callTargetStateIndex,
                           ULONG*                            exceptionIndex,
                           ULONG*                            callTargetReturnIndex,
                           ULONG*                            returnValueIndex,
                           mdToken*                          callTargetStateToken,
                           mdToken*                          exceptionToken,
                           mdToken*                          callTargetReturnToken,
                           std::vector<ULONG>&               additionalLocalIndices);

    HRESULT WriteBeginMethodWithArgumentsArray(void* rewriterWrapperPtr, mdTypeRef integrationTypeRef,
                                               const TypeInfo* currentType, ILInstr** instruction);

protected:
    std::recursive_mutex metadata_mutex;
    // CallTarget tokens
    std::atomic<mdAssemblyRef> profilerAssemblyRef{mdAssemblyRefNil};

    // The variables 'enable_by_ref_instrumentation' and 'enable_calltarget_state_by_ref' will always be true,
    // but instead of removing them and the conditional branches they affect, we will keep the variables to make
    // future upstream pulls easier.
    const bool enable_by_ref_instrumentation  = true;
    const bool enable_calltarget_state_by_ref = true;
    std::atomic<mdTypeRef> callTargetTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> callTargetStateTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> callTargetReturnVoidTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> callTargetReturnTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> callTargetRefStructTypeRef{mdTypeRefNil};
    std::atomic<mdTypeRef> exTypeRef{mdTypeRefNil};

    ModuleMetadata* GetMetadata();
    virtual HRESULT EnsureBaseCalltargetTokens();
    mdTypeSpec      GetTargetReturnValueTypeRef(TypeSignature* returnArgument);

    virtual const WSTRING& GetCallTargetType()              = 0;
    virtual const WSTRING& GetCallTargetStateType()         = 0;
    virtual const WSTRING& GetCallTargetReturnType()        = 0;
    virtual const WSTRING& GetCallTargetReturnGenericType() = 0;
    virtual const WSTRING& GetCallTargetRefStructType()     = 0;
    virtual void AddAdditionalLocals(TypeSignature*                    methodReturnValue,
                                               const std::vector<TypeSignature>* methodTypeArguments,
                                               COR_SIGNATURE (&signatureBuffer)[500], ULONG& signatureOffset,
                                     ULONG& signatureSize);

    CallTargetTokens(ModuleMetadata* moduleMetadataPtr, const WSTRING& bytecodeInstrumentationName);

public:
    virtual int GetAdditionalLocalsCount(const std::vector<TypeSignature>& methodTypeArguments);

    mdTypeRef GetObjectTypeRef();
    mdTypeRef GetExceptionTypeRef();
    mdTypeRef GetRuntimeTypeHandleTypeRef();
    mdTypeRef GetRuntimeMethodHandleTypeRef();
    mdAssemblyRef GetCorLibAssemblyRef();
    mdToken GetCurrentTypeRef(const TypeInfo* currentType, bool& isValueType);

    bool IsRuntimeAsyncValueTypeInstanceMethod(FunctionInfo* caller);

    HRESULT ModifyLocalSigAndInitialize(void*                             rewriterWrapperPtr,
                                        TypeSignature*                    methodReturnType,
                                        const std::vector<TypeSignature>* methodTypeArguments,
                                        FunctionInfo*                     caller,
                                        ULONG*                            valueTypeIndex,
                                        ULONG*                            callTargetStateIndex,
                                        ULONG*                            exceptionIndex,
                                        ULONG*                            callTargetReturnIndex,
                                        ULONG*                            returnValueIndex,
                                        mdToken*                          callTargetStateToken,
                                        mdToken*                          exceptionToken,
                                        mdToken*                          callTargetReturnToken,
                                        ILInstr**                         firstInstruction,
                                        std::vector<ULONG>&               additionalLocalIndices);

    HRESULT WriteCallTargetReturnGetReturnValue(void* rewriterWrapperPtr, mdTypeSpec callTargetReturnTypeSpec,
                                                ILInstr** instruction);
};

} // namespace trace

#endif // OTEL_CLR_PROFILER_CALLTARGET_TOKENS_H_
