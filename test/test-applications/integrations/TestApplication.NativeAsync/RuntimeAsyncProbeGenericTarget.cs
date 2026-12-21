// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.CompilerServices;

namespace TestApplication.NativeAsync;

#pragma warning disable CA1822 // Instance methods intentionally exercise instance CallTarget instrumentation.

internal sealed class RuntimeAsyncProbeGenericTarget<T>
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<T> Suspends(T value)
    {
        await Task.Yield();
        return value;
    }
}

#pragma warning restore CA1822
