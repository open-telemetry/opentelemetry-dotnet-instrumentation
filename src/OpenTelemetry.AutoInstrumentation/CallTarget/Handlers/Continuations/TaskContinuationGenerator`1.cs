// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.ExceptionServices;
using OpenTelemetry.AutoInstrumentation.Logging;

#pragma warning disable SA1649 // File name must match first type name

namespace OpenTelemetry.AutoInstrumentation.CallTarget.Handlers.Continuations;

internal class TaskContinuationGenerator<TIntegration, TTarget, TReturn, TResult> : ContinuationGenerator<TTarget, TReturn, TResult>
{
    private static readonly CallbackHandler Resolver;

#pragma warning disable CA1810 // Initialize reference type static fields inline
    static TaskContinuationGenerator()
#pragma warning restore CA1810 // Initialize reference type static fields inline
    {
        var result = IntegrationMapper.CreateAsyncEndMethodDelegate(typeof(TIntegration), typeof(TTarget), typeof(TResult));
        if (result.Method is not null)
        {
            if (result.Method.ReturnType == typeof(Task) ||
                (result.Method.ReturnType.IsGenericType && typeof(Task).IsAssignableFrom(result.Method.ReturnType)))
            {
                var asyncContinuation = (AsyncContinuationMethodDelegate)result.Method.CreateDelegate(typeof(AsyncContinuationMethodDelegate));
                Resolver = new AsyncCallbackHandler(asyncContinuation, result.PreserveContext);
            }
            else
            {
                var continuation = (ContinuationMethodDelegate)result.Method.CreateDelegate(typeof(ContinuationMethodDelegate));
                Resolver = new SyncCallbackHandler(continuation, result.PreserveContext);
            }
        }
        else
        {
            Resolver = new NoOpCallbackHandler();
        }

        if (Log.IsEnabled(LogLevel.Debug))
        {
            Log.Debug($"== TaskContinuationGenerator<{typeof(TIntegration).FullName}, {typeof(TTarget).FullName}, {typeof(TReturn).FullName}, {typeof(TResult).FullName}> using Resolver: {Resolver.GetType().FullName}");
        }
    }

    public override TReturn? SetContinuation(TTarget? instance, TReturn? returnValue, Exception? exception, in CallTargetState state)
    {
        return Resolver.ExecuteCallback(instance, returnValue, exception, in state);
    }

    private class SyncCallbackHandler : CallbackHandler
    {
        private readonly ContinuationMethodDelegate _continuation;
        private readonly bool _preserveContext;

        public SyncCallbackHandler(ContinuationMethodDelegate continuation, bool preserveContext)
        {
            _continuation = continuation;
            _preserveContext = preserveContext;
        }

        public override TReturn? ExecuteCallback(TTarget? instance, TReturn? returnValue, Exception? exception, in CallTargetState state)
        {
            if (exception != null || returnValue == null)
            {
                try
                {
                    _continuation(instance, default, exception, in state);
                }
                catch (Exception ex) when (!CallTargetBubbleUpException.IsCallTargetBubbleUpException(ex))
                {
                    IntegrationOptions<TIntegration, TTarget>.LogException(ex, "Exception occurred when calling the CallTarget integration continuation.");
                }

                return returnValue;
            }

            var previousTask = FromTReturn<Task<TResult>>(returnValue);
            if (previousTask.Status == TaskStatus.RanToCompletion)
            {
                try
                {
                    return ToTReturn(Task.FromResult(_continuation(instance, previousTask.Result, default, in state)));
                }
                catch (Exception ex) when (!CallTargetBubbleUpException.IsCallTargetBubbleUpException(ex))
                {
                    // A failing integration must leave the target's result unchanged.
                    IntegrationOptions<TIntegration, TTarget>.LogException(ex, "Exception occurred when calling the CallTarget integration continuation.");
                    return returnValue;
                }
            }

            return ToTReturn(ContinuationAction(previousTask, instance, state));
        }

        private async Task<TResult?> ContinuationAction(Task<TResult> previousTask, TTarget? target, CallTargetState state)
        {
            if (!previousTask.IsCompleted)
            {
                await new NoThrowAwaiter(previousTask, _preserveContext);
            }

            TResult? taskResult = default;
            Exception? exception = null;
            if (previousTask.Status == TaskStatus.RanToCompletion)
            {
#pragma warning disable CA1849 // 'Task<TResult>.Result' synchronously blocks. Use await instead. It is fine, as we already checked the task is completed.
                taskResult = previousTask.Result;
#pragma warning restore CA1849 // 'Task<TResult>.Result' synchronously blocks. Use await instead. It is fine, as we already checked the task is completed.
            }
            else if (previousTask.Status == TaskStatus.Faulted)
            {
                exception = previousTask.Exception?.GetBaseException();
            }
            else if (previousTask.Status == TaskStatus.Canceled)
            {
                try
                {
                    // The only supported way to extract the cancellation exception is to await the task
                    await previousTask.ConfigureAwait(_preserveContext);
                }
                catch (Exception ex)
                {
                    exception = ex;
                }
            }

            // A failing integration must leave the target's result unchanged.
            TResult? continuationResult = taskResult;
            try
            {
                // *
                // Calls the CallTarget integration continuation, exceptions here should never bubble up to the application, unless they are a CallTargetBubbleUpException
                // *
                continuationResult = _continuation(target, taskResult, exception, in state);
            }
            catch (Exception ex) when (!CallTargetBubbleUpException.IsCallTargetBubbleUpException(ex))
            {
                IntegrationOptions<TIntegration, TTarget>.LogException(ex, "Exception occurred when calling the CallTarget integration continuation.");
            }

            // *
            // If the original task throws an exception we rethrow it here.
            // *
            if (exception != null)
            {
                ExceptionDispatchInfo.Capture(exception).Throw();
            }

            return continuationResult;
        }
    }

    private class AsyncCallbackHandler : CallbackHandler
    {
        private readonly AsyncContinuationMethodDelegate _asyncContinuation;
        private readonly bool _preserveContext;

        public AsyncCallbackHandler(AsyncContinuationMethodDelegate asyncContinuation, bool preserveContext)
        {
            _asyncContinuation = asyncContinuation;
            _preserveContext = preserveContext;
        }

        public override TReturn? ExecuteCallback(TTarget? instance, TReturn? returnValue, Exception? exception, in CallTargetState state)
        {
            var previousTask = returnValue == null ? null : FromTReturn<Task<TResult>>(returnValue);
            return ToTReturn(ContinuationAction(previousTask, instance, state, exception));
        }

        private async Task<TResult?> ContinuationAction(Task<TResult>? previousTask, TTarget? target, CallTargetState state, Exception? exception)
        {
            TResult? taskResult = default;
            if (previousTask is not null)
            {
                if (!previousTask.IsCompleted)
                {
                    await new NoThrowAwaiter(previousTask, _preserveContext);
                }

                if (previousTask.Status == TaskStatus.RanToCompletion)
                {
#pragma warning disable CA1849 // 'Task<TResult>.Result' synchronously blocks. Use await instead. It is fine, as we already checked the task is completed.
                    taskResult = previousTask.Result;
#pragma warning restore CA1849 // 'Task<TResult>.Result' synchronously blocks. Use await instead. It is fine, as we already checked the task is completed.
                }
                else if (previousTask.Status == TaskStatus.Faulted)
                {
                    exception ??= previousTask.Exception?.GetBaseException();
                }
                else if (previousTask.Status == TaskStatus.Canceled)
                {
                    try
                    {
                        // The only supported way to extract the cancellation exception is to await the task
                        await previousTask.ConfigureAwait(_preserveContext);
                    }
                    catch (Exception ex)
                    {
                        exception ??= ex;
                    }
                }
            }

            // A failing integration must leave the target's result unchanged.
            TResult? continuationResult = taskResult;
            try
            {
                // *
                // Calls the CallTarget integration continuation, exceptions here should never bubble up to the application, unless they are a CallTargetBubbleUpException
                // *
                continuationResult = await _asyncContinuation(target, taskResult, exception, in state).ConfigureAwait(_preserveContext);
            }
            catch (Exception ex) when (!CallTargetBubbleUpException.IsCallTargetBubbleUpException(ex))
            {
                IntegrationOptions<TIntegration, TTarget>.LogException(ex, "Exception occurred when calling the CallTarget integration continuation.");
            }

            // *
            // If the original task throws an exception we rethrow it here.
            // *
            if (exception != null)
            {
                ExceptionDispatchInfo.Capture(exception).Throw();
            }

            return continuationResult;
        }
    }
}
