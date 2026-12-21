// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using TestLibrary.NativeAsync;

namespace TestApplication.NativeAsync;

internal static class RuntimeAsyncCallTargetTests
{
    public static async Task RunAsync()
    {
        VerifyRuntimeAsyncMethods(typeof(RuntimeAsyncProbeTarget));
        VerifyRuntimeAsyncMethods(typeof(RuntimeAsyncProbeStruct));
        VerifyRuntimeAsyncMethods(typeof(RuntimeAsyncProbeStaticTarget));
        VerifyRuntimeAsyncMethods(typeof(RuntimeAsyncProbeGenericTarget<int>));
        var target = new RuntimeAsyncProbeTarget();
        var structTarget = new RuntimeAsyncProbeStruct(41);
        await Run(() => RuntimeAsyncProbeStaticTarget.CompletesTask()).ConfigureAwait(false);
        await Run(() => RuntimeAsyncProbeStaticTarget.SuspendsTask()).ConfigureAwait(false);
        await Run(() => VerifyResult(RuntimeAsyncProbeStaticTarget.CompletesTaskOfT(), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(RuntimeAsyncProbeStaticTarget.SuspendsTaskOfT(), 42)).ConfigureAwait(false);
        await Run(() => RuntimeAsyncProbeStaticTarget.CompletesValueTask().AsTask()).ConfigureAwait(false);
        await Run(() => RuntimeAsyncProbeStaticTarget.SuspendsValueTask().AsTask()).ConfigureAwait(false);
        await Run(() => VerifyResult(RuntimeAsyncProbeStaticTarget.CompletesValueTaskOfT().AsTask(), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(RuntimeAsyncProbeStaticTarget.SuspendsValueTaskOfT().AsTask(), 42)).ConfigureAwait(false);
        await Run(() => target.CompletesTask()).ConfigureAwait(false);
        await Run(() => target.SuspendsTask()).ConfigureAwait(false);
        await Run(() => VerifyResult(target.CompletesTaskOfT(), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(target.SuspendsTaskOfT(), 42)).ConfigureAwait(false);
        await Run(() => target.CompletesValueTask().AsTask()).ConfigureAwait(false);
        await Run(() => target.SuspendsValueTask().AsTask()).ConfigureAwait(false);
        await Run(() => VerifyResult(target.CompletesValueTaskOfT().AsTask(), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(target.SuspendsValueTaskOfT().AsTask(), 42)).ConfigureAwait(false);
        await Run(() => structTarget.CompletesTask(), structInstance: true).ConfigureAwait(false);
        await Run(() => structTarget.SuspendsTask(), structInstance: true).ConfigureAwait(false);
        await Run(() => VerifyResult(structTarget.CompletesTaskOfT(), 42), structInstance: true).ConfigureAwait(false);
        await Run(() => VerifyResult(structTarget.SuspendsTaskOfT(), 42), structInstance: true).ConfigureAwait(false);
        await Run(() => structTarget.CompletesValueTask().AsTask(), structInstance: true).ConfigureAwait(false);
        await Run(() => structTarget.SuspendsValueTask().AsTask(), structInstance: true).ConfigureAwait(false);
        await Run(() => VerifyResult(structTarget.CompletesValueTaskOfT().AsTask(), 42), structInstance: true).ConfigureAwait(false);
        await Run(() => VerifyResult(structTarget.SuspendsValueTaskOfT().AsTask(), 42), structInstance: true).ConfigureAwait(false);
        await Run(() => VerifyResult(new RuntimeAsyncProbeGenericTarget<int>().Suspends(42), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(new RuntimeAsyncProbeGenericTarget<string>().Suspends("generic"), "generic")).ConfigureAwait(false);
        await Run(() => VerifyResult(target.WithOneArgument(42), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(target.WithNineArguments(1, 2, 3, 4, 5, 6, 7, 8, 6), 42)).ConfigureAwait(false);

        await Run(() => VerifyResult(target.GenericMethod(42), 42)).ConfigureAwait(false);
        await Run(() => VerifyResult(target.GenericMethod("generic"), "generic")).ConfigureAwait(false);

        foreach (var failure in new[] { "begin", "end", "async" })
        {
            await Run(() => VerifyResult(target.CompletesTaskOfT(), 42), failure).ConfigureAwait(false);
            await Run(() => VerifyResult(target.SuspendsTaskOfT(), 42), failure).ConfigureAwait(false);
            await Run(target.CompletesTask, failure).ConfigureAwait(false);
            await Run(target.SuspendsTask, failure).ConfigureAwait(false);
            await Run(() => target.CompletesValueTask().AsTask(), failure).ConfigureAwait(false);
            await Run(() => target.SuspendsValueTask().AsTask(), failure).ConfigureAwait(false);
            await Run(() => VerifyResult(target.CompletesValueTaskOfT().AsTask(), 42), failure).ConfigureAwait(false);
            await Run(() => VerifyResult(target.SuspendsValueTaskOfT().AsTask(), 42), failure).ConfigureAwait(false);
        }

        await Run(() => VerifyResult(new RuntimeAsyncProbeGenericTarget<string>().Suspends("generic"), "replacement"), replaceResult: true).ConfigureAwait(false);
        await Run(() => VerifyResult(target.CompletesTaskOfT(), 73), replaceResult: true).ConfigureAwait(false);
        await Run(() => VerifyResult(target.SuspendsTaskOfT(), 73), replaceResult: true).ConfigureAwait(false);
        await Run(() => VerifyResult(target.SuspendsValueTaskOfT().AsTask(), 73), replaceResult: true).ConfigureAwait(false);
        await Run(() => ExpectFailure(target.ThrowsBeforeSuspending)).ConfigureAwait(false);
        await Run(() => ExpectFailure(target.ThrowsAfterSuspending)).ConfigureAwait(false);

        foreach (var failure in new[] { "bubble-begin", "bubble-async" })
        {
            RuntimeAsyncProbeIntegration.Reset();
            RuntimeAsyncProbeIntegration.Failure = failure;
            await ExpectFailure(target.CompletesTask).ConfigureAwait(false);
            RuntimeAsyncProbeIntegration.Reset();
            RuntimeAsyncProbeIntegration.Failure = failure;
            await ExpectFailure(target.SuspendsTask).ConfigureAwait(false);
        }

        await VerifyResult(target.AsyncOnly(), 42).ConfigureAwait(false);
        await VerifyResult(target.EndOnly(), 73).ConfigureAwait(false);
        Ensure(RuntimeAsyncOnlyProbeIntegration.Calls == 1, "async-only callback");
        Ensure(RuntimeAsyncEndOnlyProbeIntegration.Calls == 1, "end-only callback");
    }

    private static void VerifyRuntimeAsyncMethods(Type type)
    {
        foreach (var method in type.GetMethods(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.DeclaredOnly))
        {
            if (method.Name != nameof(ToString))
            {
                Ensure(((int)method.MethodImplementationFlags & 0x2000) != 0, "runtime-async compilation: " + method.Name);
            }
        }
    }

    private static async Task Run(Func<Task> action, string? failure = null, bool structInstance = false, bool replaceResult = false)
    {
        RuntimeAsyncProbeIntegration.Reset();
        RuntimeAsyncProbeIntegration.Failure = failure;
        RuntimeAsyncProbeIntegration.ReplaceResult = replaceResult;
        await action().ConfigureAwait(false);
        Ensure(RuntimeAsyncProbeIntegration.BeginCalls == 1, "begin callback");
        Ensure(RuntimeAsyncProbeIntegration.AsyncCalls == 1, "async callback");
        Ensure(RuntimeAsyncProbeIntegration.EndCalls == 1, "end callback");
        if (structInstance)
        {
            Ensure(RuntimeAsyncProbeIntegration.LastInstance == "41", "struct instance after suspension");
        }
    }

    private static async Task VerifyResult<T>(Task<T> task, T expected)
    {
        var result = await task.ConfigureAwait(false);
        Ensure(EqualityComparer<T>.Default.Equals(result, expected), "return value");
    }

    private static async Task ExpectFailure(Func<Task> action)
    {
        try
        {
            await action().ConfigureAwait(false);
        }
        catch (InvalidOperationException)
        {
            return;
        }

        throw new InvalidOperationException("Expected failure");
    }

    private static void Ensure(bool condition, string check)
    {
        if (!condition)
        {
            throw new InvalidOperationException("Runtime-async CallTarget check failed: " + check);
        }
    }
}
