// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class ThrowingAsyncEndIntegration
{
    public static int AsyncCalls { get; private set; }

    public static int EndCalls { get; private set; }

    public static void Reset()
    {
        AsyncCalls = 0;
        EndCalls = 0;
    }

    internal static TReturn OnAsyncMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
    {
        AsyncCalls++;
        throw new InvalidOperationException("Expected integration callback failure");
    }

    internal static CallTargetReturn<TReturn> OnMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
    {
        EndCalls++;
        return new CallTargetReturn<TReturn>(returnValue);
    }
}
