// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.CallTarget.Handlers;
using OpenTelemetry.AutoInstrumentation.CallTarget.Handlers.Continuations;

namespace OpenTelemetry.AutoInstrumentation.Tests.CallTarget;

public class ContinuationGeneratorExceptionTests
{
    public static IEnumerable<object[]> AsyncCases()
    {
        foreach (var shape in Shapes())
        {
            foreach (var asyncCallback in new[] { false, true })
            {
                foreach (var completed in new[] { false, true })
                {
                    foreach (var faulted in new[] { false, true })
                    {
                        yield return [shape, asyncCallback, completed, faulted];
                    }
                }
            }
        }
    }

    public static IEnumerable<object[]> MissingTaskCases()
    {
        foreach (var shape in Shapes())
        {
            foreach (var asyncCallback in new[] { false, true })
            {
                yield return [shape, asyncCallback, true];
                if (shape is "Task" or "TaskOfT")
                {
                    yield return [shape, asyncCallback, false];
                }
            }
        }
    }

    [Theory]
    [MemberData(nameof(AsyncCases))]
    public async Task ThrowingCallbackPreservesTargetOutcome(string shape, bool asyncCallback, bool completed, bool faulted)
    {
        var targetException = new InvalidOperationException("target failure");
        var target = new CallbackTarget { CallbackException = new InvalidOperationException("callback failure") };
        var source = new TaskCompletionSource<string>();
        if (completed)
        {
            Complete(source, faulted, targetException);
        }

        var result = SetContinuation(shape, asyncCallback, source.Task, null, target);
        Assert.NotNull(result);
        Complete(source, faulted, targetException);
        if (faulted)
        {
            Assert.Same(targetException, await Assert.ThrowsAsync<InvalidOperationException>(() => result));
        }
        else if (shape is "TaskOfT" or "ValueTaskOfT")
        {
            var withResult = Assert.IsAssignableFrom<Task<string>>(result);
            Assert.Equal("original", await withResult.ConfigureAwait(true));
        }
        else
        {
            await result.ConfigureAwait(true);
        }

        Assert.Equal(1, target.Calls);
        Assert.Same(faulted ? targetException : null, target.SeenException);
    }

    [Theory]
    [MemberData(nameof(AsyncCases))]
    public async Task WrappedBubbleUpExceptionReachesCaller(string shape, bool asyncCallback, bool completed, bool faulted)
    {
        var exception = new InvalidOperationException("wrapper", new CallTargetBubbleUpException("bubble up"));
        var target = new CallbackTarget { CallbackException = exception };
        var source = new TaskCompletionSource<string>();
        var targetException = new InvalidOperationException("target failure");
        if (completed)
        {
            Complete(source, faulted, targetException);
        }

        var observed = await Assert.ThrowsAsync<InvalidOperationException>(() =>
        {
            var result = SetContinuation(shape, asyncCallback, source.Task, null, target);
            Complete(source, faulted, targetException);
            return Assert.IsAssignableFrom<Task>(result);
        });

        Assert.Same(exception, observed);
        Assert.Equal(1, target.Calls);
    }

    [Theory]
    [MemberData(nameof(MissingTaskCases))]
    public async Task ThrowingCallbackWithoutTaskPreservesTargetOutcome(string shape, bool asyncCallback, bool targetThrows)
    {
        var exception = targetThrows ? new InvalidOperationException("target failure") : null;
        var target = new CallbackTarget { CallbackException = new InvalidOperationException("callback failure") };
        var result = SetContinuation(shape, asyncCallback, null, exception, target);

        if (!asyncCallback && shape is "Task" or "TaskOfT")
        {
            Assert.Null(result);
        }
        else
        {
            Assert.NotNull(result);
            var observed = await Record.ExceptionAsync(() => result);
            if (observed is not null)
            {
                // The rewritten method rethrows the target's exception; the callback must not replace it.
                Assert.Same(exception, observed);
            }
        }

        Assert.Equal(1, target.Calls);
        Assert.Same(exception, target.SeenException);
    }

    [Theory]
    [MemberData(nameof(MissingTaskCases))]
    public async Task BubbleUpExceptionWithoutTaskReachesCaller(string shape, bool asyncCallback, bool targetThrows)
    {
        var exception = new InvalidOperationException("wrapper", new CallTargetBubbleUpException("bubble up"));
        var targetException = targetThrows ? new InvalidOperationException("target failure") : null;
        var target = new CallbackTarget { CallbackException = exception };
        Exception observed;
        if (asyncCallback)
        {
            observed = await Assert.ThrowsAsync<InvalidOperationException>(() =>
                Assert.IsAssignableFrom<Task>(SetContinuation(shape, true, null, targetException, target)));
        }
        else
        {
            observed = Assert.Throws<InvalidOperationException>(() =>
            {
                _ = SetContinuation(shape, false, null, targetException, target);
            });
        }

        Assert.Same(exception, observed);
        Assert.Equal(1, target.Calls);
    }

    [Fact]
    public void CompletedTaskCallbackFailureStillRestoresActivityAndRunsOnMethodEnd()
    {
        using var previous = new Activity("previous");
        previous.Start();
        using var current = new Activity("current");
        current.Start();
        var state = new CallTargetState(previous, CallTargetState.GetDefault());
        var target = new CallbackTarget { CallbackException = new InvalidOperationException("callback failure") };

        var result = CallTargetInvoker.EndMethod<SyncIntegration, CallbackTarget, Task<string>>(
            target, Task.FromResult("original"), null, in state);

        Assert.Same(previous, Activity.Current);
        Assert.True(target.MethodEndCalled);
        Assert.Equal(TaskStatus.RanToCompletion, result.GetReturnValue()!.Status);
    }

    private static IEnumerable<string> Shapes()
    {
        yield return "Task";
        yield return "TaskOfT";
#if NET
        yield return "ValueTask";
        yield return "ValueTaskOfT";
#endif
    }

    private static void Complete(TaskCompletionSource<string> source, bool faulted, Exception exception)
    {
        if (faulted)
        {
            source.TrySetException(exception);
        }
        else
        {
            source.TrySetResult("original");
        }
    }

    private static Task? SetContinuation(string shape, bool asyncCallback, Task<string>? original, Exception? exception, CallbackTarget target)
        => asyncCallback
            ? SetContinuation<AsyncIntegration>(shape, original, exception, target)
            : SetContinuation<SyncIntegration>(shape, original, exception, target);

    private static Task? SetContinuation<TIntegration>(string shape, Task<string>? original, Exception? exception, CallbackTarget target)
    {
        var state = CallTargetState.GetDefault();
        return shape switch
        {
            "Task" => new TaskContinuationGenerator<TIntegration, CallbackTarget, Task>().SetContinuation(target, original, exception, in state),
            "TaskOfT" => new TaskContinuationGenerator<TIntegration, CallbackTarget, Task<string>, string>().SetContinuation(target, original, exception, in state),
#if NET
            "ValueTask" => new ValueTaskContinuationGenerator<TIntegration, CallbackTarget, ValueTask>().SetContinuation(target, original is null ? default : new ValueTask(original), exception, in state).AsTask(),
            "ValueTaskOfT" => new ValueTaskContinuationGenerator<TIntegration, CallbackTarget, ValueTask<string>, string>().SetContinuation(target, original is null ? default : new ValueTask<string>(original), exception, in state).AsTask(),
#endif
            _ => throw new ArgumentOutOfRangeException(nameof(shape)),
        };
    }

    private sealed class CallbackTarget
    {
        internal Exception? CallbackException { get; set; }

        internal int Calls { get; private set; }

        internal Exception? SeenException { get; private set; }

        internal bool MethodEndCalled { get; set; }

        internal TReturn Invoke<TReturn>(TReturn returnValue, Exception? exception)
        {
            Calls++;
            SeenException = exception;
            if (CallbackException is { } failure)
            {
                throw failure;
            }

            return returnValue;
        }
    }

#pragma warning disable CA1812 // Types are instantiated through CallTarget generic arguments.
    private sealed class SyncIntegration
    {
        internal static TReturn OnAsyncMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
            => ((CallbackTarget)(object)instance!).Invoke(returnValue, exception);

        internal static CallTargetReturn<TReturn> OnMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
        {
            ((CallbackTarget)(object)instance!).MethodEndCalled = true;
            return new CallTargetReturn<TReturn>(returnValue);
        }
    }

    private sealed class AsyncIntegration
    {
        internal static async Task<TReturn> OnAsyncMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, CallTargetState state)
        {
            await Task.Yield();
            return ((CallbackTarget)(object)instance!).Invoke(returnValue, exception);
        }
    }
#pragma warning restore CA1812 // Types are instantiated through CallTarget generic arguments.

}
