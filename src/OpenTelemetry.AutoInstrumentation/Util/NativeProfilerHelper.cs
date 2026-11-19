// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Runtime.CompilerServices;

namespace OpenTelemetry.AutoInstrumentation.Util;

/// <summary>
/// Reports whether the native profiler successfully initialized and processed this module.
/// </summary>
internal static class NativeProfilerHelper
{
    // The initialized native profiler replaces this body in both StartupHook and the managed
    // instrumentation, on .NET and .NET Framework, including additional module copies.
    // For the managed instrumentation this happens alongside P/Invoke-map rewriting. Availability
    // never resolves another native library; all native calls retain the existing binding to the
    // same profiler module. This records initialization, not later detach. Older native profilers
    // leave it false. Never inline the default into a caller.
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static bool IsProfilerInitialized() => false;
}
