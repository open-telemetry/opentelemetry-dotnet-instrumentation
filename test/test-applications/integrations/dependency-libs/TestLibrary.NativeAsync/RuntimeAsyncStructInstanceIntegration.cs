// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Reflection;
using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace TestLibrary.NativeAsync;

public static class RuntimeAsyncStructInstanceIntegration
{
    public static int Calls { get; private set; }

    public static int ReceivedSeed { get; private set; }

    internal static int OnAsyncMethodEnd<TTarget>(TTarget instance, int returnValue, Exception? exception, in CallTargetState state)
    {
        Calls++;
        // Read the receiver in the end callback, after the target has suspended.
        // Reading it only in the method body would not detect a lost byref `this` in the epilogue.
        ReceivedSeed = (int)typeof(TTarget).GetField("_seed", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(instance)!;
        return returnValue;
    }
}
