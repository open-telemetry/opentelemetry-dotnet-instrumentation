// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.CompilerServices;

namespace TestApplication.NativeAsync;

#pragma warning disable CA1822 // Instance methods intentionally exercise instance CallTarget instrumentation.

internal sealed class RuntimeAsyncProbeTarget
{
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

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> AsyncOnly()
    {
        await Task.Yield();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> EndOnly()
    {
        await Task.Yield();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> ThrowsBeforeSuspending()
    {
        Throw();
        await Task.Yield();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> ThrowsAfterSuspending()
    {
        await Task.Yield();
        Throw();
        return 42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> WithOneArgument(int value)
    {
        await Task.Yield();
        return value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<int> WithNineArguments(int a, int b, int c, int d, int e, int f, int g, int h, int i)
    {
        await Task.Yield();
        return a + b + c + d + e + f + g + h + i;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public async Task<T> GenericMethod<T>(T value)
    {
        await Task.Yield();
        return value;
    }

    private static void Throw() => throw new InvalidOperationException("target failure");
}

#pragma warning restore CA1822
