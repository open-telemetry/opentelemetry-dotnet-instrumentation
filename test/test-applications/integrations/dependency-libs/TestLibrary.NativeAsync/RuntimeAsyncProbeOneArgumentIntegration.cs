// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class RuntimeAsyncProbeOneArgumentIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget, TArg1>(TTarget instance, TArg1 arg1)
        => RuntimeAsyncProbeIntegration.OnMethodBegin(instance);

    internal static TReturn OnAsyncMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
        => RuntimeAsyncProbeIntegration.OnAsyncMethodEnd(instance, returnValue, exception, in state);

    internal static CallTargetReturn<TReturn> OnMethodEnd<TTarget, TReturn>(TTarget instance, TReturn returnValue, Exception? exception, in CallTargetState state)
        => RuntimeAsyncProbeIntegration.OnMethodEnd(instance, returnValue, exception, in state);
}
