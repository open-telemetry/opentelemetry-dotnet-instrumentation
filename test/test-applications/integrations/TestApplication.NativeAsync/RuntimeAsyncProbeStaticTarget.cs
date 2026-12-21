// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.CompilerServices;

namespace TestApplication.NativeAsync;

#pragma warning disable CA1822 // Instance methods intentionally exercise instance CallTarget instrumentation.

internal static class RuntimeAsyncProbeStaticTarget
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async Task CompletesTask()
    {
        await Task.CompletedTask.ConfigureAwait(false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async Task SuspendsTask()
    {
        await Task.Yield();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async Task<int> CompletesTaskOfT()
    {
        await Task.CompletedTask.ConfigureAwait(false);
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async Task<int> SuspendsTaskOfT()
    {
        await Task.Yield();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async ValueTask CompletesValueTask()
    {
        await Task.CompletedTask.ConfigureAwait(false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async ValueTask SuspendsValueTask()
    {
        await Task.Yield();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async ValueTask<int> CompletesValueTaskOfT()
    {
        await Task.CompletedTask.ConfigureAwait(false);
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static async ValueTask<int> SuspendsValueTaskOfT()
    {
        await Task.Yield();
        return 42;
    }
}

#pragma warning restore CA1822
