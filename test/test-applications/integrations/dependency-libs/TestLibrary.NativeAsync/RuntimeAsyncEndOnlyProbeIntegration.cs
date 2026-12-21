// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class RuntimeAsyncEndOnlyProbeIntegration
{
    public static int Calls { get; private set; }

    internal static CallTargetReturn<Task<int>> OnMethodEnd<TTarget>(TTarget instance, Task<int> returnValue, Exception? exception, in CallTargetState state)
    {
        Calls++;
        return new CallTargetReturn<Task<int>>(Task.FromResult(73));
    }
}
