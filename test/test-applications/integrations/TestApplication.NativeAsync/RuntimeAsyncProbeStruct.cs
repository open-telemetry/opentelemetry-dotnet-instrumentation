// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.CompilerServices;

namespace TestApplication.NativeAsync;

#pragma warning disable CA1822 // Instance methods intentionally exercise instance CallTarget instrumentation.

internal readonly struct RuntimeAsyncProbeStruct
{
    private readonly int _seed;

    public RuntimeAsyncProbeStruct(int seed) => _seed = seed;

    public override string ToString() => _seed.ToString(System.Globalization.CultureInfo.InvariantCulture);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task CompletesTask()
    {
        await Task.CompletedTask.ConfigureAwait(false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task SuspendsTask()
    {
        await Task.Yield();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> CompletesTaskOfT()
    {
        await Task.CompletedTask.ConfigureAwait(false);
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> SuspendsTaskOfT()
    {
        await Task.Yield();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async ValueTask CompletesValueTask()
    {
        await Task.CompletedTask.ConfigureAwait(false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async ValueTask SuspendsValueTask()
    {
        await Task.Yield();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async ValueTask<int> CompletesValueTaskOfT()
    {
        await Task.CompletedTask.ConfigureAwait(false);
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async ValueTask<int> SuspendsValueTaskOfT()
    {
        await Task.Yield();
        return 42;
    }
}

#pragma warning restore CA1822
