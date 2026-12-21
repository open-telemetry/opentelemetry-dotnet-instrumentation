// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class RuntimeAsyncOnlyProbeIntegration
{
    public static int Calls { get; private set; }

    internal static int OnAsyncMethodEnd<TTarget>(TTarget instance, int returnValue, Exception? exception, in CallTargetState state)
    {
        Calls++;
        return returnValue;
    }
}
