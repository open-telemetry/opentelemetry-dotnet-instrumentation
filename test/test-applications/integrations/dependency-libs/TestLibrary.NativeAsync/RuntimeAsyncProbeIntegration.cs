// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation;
using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class RuntimeAsyncProbeIntegration
{
    public static int BeginCalls { get; private set; }

    public static int AsyncCalls { get; private set; }

    public static int EndCalls { get; private set; }

    public static string? LastInstance { get; private set; }

    public static string? Failure { get; set; }

    public static bool ReplaceResult { get; set; }

    public static void Reset()
    {
        BeginCalls = 0;
        AsyncCalls = 0;
        EndCalls = 0;
        LastInstance = null;
        Failure = null;
        ReplaceResult = false;
    }

    internal static CallTargetState OnMethodBegin<TTarget>(TTarget instance)
    {
        BeginCalls++;
        Fail("begin");
        return CallTargetState.GetDefault();
    }

    internal static TReturn OnAsyncMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
    {
        AsyncCalls++;
        LastInstance = instance?.ToString();
        Fail("async");
        return ReplaceResult
            ? typeof(TReturn) == typeof(string) ? (TReturn)(object)"replacement" : (TReturn)(object)73
            : returnValue;
    }

    internal static CallTargetReturn<TReturn> OnMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
    {
        EndCalls++;
        Fail("end");
        return new CallTargetReturn<TReturn>(returnValue);
    }

    internal static IEnumerable<NativeCallTargetDefinition2> GetDefinitions()
    {
        yield return Definition("RuntimeAsyncProbeStaticTarget", "CompletesTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "SuspendsTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "CompletesTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "SuspendsTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "CompletesValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "SuspendsValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "CompletesValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStaticTarget", "SuspendsValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "CompletesTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "SuspendsTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "CompletesTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "SuspendsTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "CompletesValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "SuspendsValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "CompletesValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "SuspendsValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "CompletesTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "SuspendsTask", ["System.Threading.Tasks.Task"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "CompletesTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "SuspendsTaskOfT", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "CompletesValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "SuspendsValueTask", ["System.Threading.Tasks.ValueTask"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "CompletesValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeStruct", "SuspendsValueTaskOfT", ["System.Threading.Tasks.ValueTask`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "ThrowsBeforeSuspending", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "ThrowsAfterSuspending", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "AsyncOnly", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncOnlyProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "EndOnly", ["System.Threading.Tasks.Task`1<System.Int32>"], typeof(RuntimeAsyncEndOnlyProbeIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "WithOneArgument", ["System.Threading.Tasks.Task`1<System.Int32>", "System.Int32"], typeof(RuntimeAsyncProbeOneArgumentIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "WithNineArguments", ["System.Threading.Tasks.Task`1<System.Int32>", "System.Int32", "System.Int32", "System.Int32", "System.Int32", "System.Int32", "System.Int32", "System.Int32", "System.Int32", "System.Int32"], typeof(RuntimeAsyncProbeNineArgumentsIntegration));
        yield return Definition("RuntimeAsyncProbeTarget", "GenericMethod", ["System.Threading.Tasks.Task`1<!!0>", "!!0"], typeof(RuntimeAsyncProbeOneArgumentIntegration));
        yield return Definition("RuntimeAsyncProbeGenericTarget`1", "Suspends", ["System.Threading.Tasks.Task`1<!0>", "!0"], typeof(RuntimeAsyncProbeOneArgumentIntegration));
    }

    private static NativeCallTargetDefinition2 Definition(string type, string method, string[] signature, Type integration)
        => new(
            "TestApplication.NativeAsync",
            "TestApplication.NativeAsync." + type,
            method,
            signature,
            1,
            0,
            0,
            1,
            ushort.MaxValue,
            ushort.MaxValue,
            integration.Assembly.FullName!,
            integration.FullName!,
            0,
            1);

    private static void Fail(string stage)
    {
        if (Failure == stage)
        {
            throw new InvalidOperationException("callback failure");
        }

        if (Failure == "bubble-" + stage)
        {
            throw new InvalidOperationException("wrapper", new CallTargetBubbleUpException("bubble up"));
        }
    }
}
