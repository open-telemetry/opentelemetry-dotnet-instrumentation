// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
#if NETFRAMEWORK
using Microsoft.Win32.SafeHandles;
#endif
using OpenTelemetry.AutoInstrumentation.ContinuousProfiler;

namespace OpenTelemetry.AutoInstrumentation;

internal static class NativeMethods
{
    private static readonly bool IsWindows = RuntimeInformation.IsOSPlatform(OSPlatform.Windows);

    public static int RegisterCallTargetDefinitions(string id, NativeCallTargetDefinition2[] methodArrays, uint enabledCategories)
    {
        if (methodArrays is null || methodArrays.Length == 0)
        {
            return 0;
        }

        return IsWindows
            ? Windows.RegisterCallTargetDefinitions(id, methodArrays, methodArrays.Length, enabledCategories)
            : NonWindows.RegisterCallTargetDefinitions(id, methodArrays, methodArrays.Length, enabledCategories);
    }

    public static void AddInstrumentations(string id, NativeCallTargetDefinition[] methodArrays)
    {
        if (methodArrays is null || methodArrays.Length == 0)
        {
            return;
        }

        if (IsWindows)
        {
            Windows.AddInstrumentations(id, methodArrays, methodArrays.Length);
        }
        else
        {
            NonWindows.AddInstrumentations(id, methodArrays, methodArrays.Length);
        }
    }

    public static void AddDerivedInstrumentations(string id, NativeCallTargetDefinition[] methodArrays)
    {
        if (methodArrays is null || methodArrays.Length == 0)
        {
            return;
        }

        if (IsWindows)
        {
            Windows.AddDerivedInstrumentations(id, methodArrays, methodArrays.Length);
        }
        else
        {
            NonWindows.AddDerivedInstrumentations(id, methodArrays, methodArrays.Length);
        }
    }

    public static void AddInterfaceInstrumentations(string id, NativeCallTargetDefinition[] methodArrays)
    {
        if (methodArrays is null || methodArrays.Length == 0)
        {
            return;
        }

        if (IsWindows)
        {
            Windows.AddInterfaceInstrumentations(id, methodArrays, methodArrays.Length);
        }
        else
        {
            NonWindows.AddInterfaceInstrumentations(id, methodArrays, methodArrays.Length);
        }
    }

#if NETFRAMEWORK
    public static Mutex CreateContinuousProfilerReaderMutex()
    {
        var mutex = new Mutex(false);
        try
        {
            var handle = Windows.GetContinuousProfilerReaderMutex();
            if (handle.IsInvalid)
            {
                handle.Dispose();
                throw new InvalidOperationException("Failed to obtain the process-private continuous profiler reader mutex.");
            }

            mutex.SafeWaitHandle.Dispose();
            mutex.SafeWaitHandle = handle;
            return mutex;
        }
        catch
        {
            mutex.Dispose();
            throw;
        }
    }

    public static void ShutdownContinuousProfiler()
    {
        Windows.ShutdownContinuousProfiler();
    }

    public static void SetSqlClientNetFxILRewriteEnabled(bool enabled)
    {
        if (IsWindows)
        {
            Windows.SetSqlClientNetFxILRewriteEnabled(enabled);
        }
        else
        {
            NonWindows.SetSqlClientNetFxILRewriteEnabled(enabled);
        }
    }
#endif

    public static RuntimeSamplerApplyResult ApplyContinuousProfilerConfiguration(
        RuntimeSamplerConfiguration configuration,
        RuntimeSamplerAuthority authority,
        out RuntimeSamplerState state)
    {
        configuration.StructureSize = RuntimeSamplerConfiguration.Size;
        state = RuntimeSamplerState.Create();

        try
        {
            return IsWindows
                ? Windows.ApplyContinuousProfilerConfiguration(ref configuration, authority, ref state)
                : NonWindows.ApplyContinuousProfilerConfiguration(ref configuration, authority, ref state);
        }
        catch (EntryPointNotFoundException ex)
        {
            throw new NotSupportedException("Continuous profiling requires a native profiler with runtime sampler configuration support.", ex);
        }
    }

    public static RuntimeSamplerStateQueryResult GetContinuousProfilerState(out RuntimeSamplerState state)
    {
        state = RuntimeSamplerState.Create();
        return IsWindows
            ? Windows.GetContinuousProfilerState(ref state)
            : NonWindows.GetContinuousProfilerState(ref state);
    }

    public static int ContinuousProfilerReadThreadSamples(int len, byte[] buf, out uint samplingInterval)
    {
        return IsWindows
            ? Windows.ContinuousProfilerReadThreadSamplesV2(len, buf, out samplingInterval)
            : NonWindows.ContinuousProfilerReadThreadSamplesV2(len, buf, out samplingInterval);
    }

#if NET
    public static int ContinuousProfilerReadAllocationSamples(int len, byte[] buf)
    {
        return IsWindows ? Windows.ContinuousProfilerReadAllocationSamples(len, buf) : NonWindows.ContinuousProfilerReadAllocationSamples(len, buf);
    }
#endif

    public static int SelectiveSamplerReadThreadSamples(int len, byte[] buf)
    {
        return IsWindows ? Windows.SelectiveSamplerReadThreadSamples(len, buf) : NonWindows.SelectiveSamplerReadThreadSamples(len, buf);
    }

    public static void ContinuousProfilerResetNativeContext()
    {
        if (IsWindows)
        {
            Windows.ContinuousProfilerSetNativeContext(0, 0, 0);
        }
        else
        {
            NonWindows.ContinuousProfilerSetNativeContext(0, 0, 0);
        }
    }

    public static void ContinuousProfilerSetNativeContext(Activity activity)
    {
        if (!TryParseSpanContext(activity, out var traceIdHigh, out var traceIdLow, out var spanId))
        {
            return;
        }

        if (IsWindows)
        {
            Windows.ContinuousProfilerSetNativeContext(traceIdHigh, traceIdLow, spanId);
        }
        else
        {
            NonWindows.ContinuousProfilerSetNativeContext(traceIdHigh, traceIdLow, spanId);
        }
    }

    public static void ContinuousProfilerNotifySpanStopped(Activity activity)
    {
        if (!TryParseSpanContext(activity, out var traceIdHigh, out var traceIdLow, out var spanId))
        {
            return;
        }

        if (IsWindows)
        {
            Windows.ContinuousProfilerNotifySpanStopped(traceIdHigh, traceIdLow, spanId);
        }
        else
        {
            NonWindows.ContinuousProfilerNotifySpanStopped(traceIdHigh, traceIdLow, spanId);
        }
    }

    public static void SelectiveSamplingStart(ActivityTraceId traceId)
    {
        if (!TryParseTraceContext(traceId, out var traceIdHigh, out var traceIdLow))
        {
            return;
        }

        if (IsWindows)
        {
            Windows.SelectiveSamplingStart(traceIdHigh, traceIdLow);
        }
        else
        {
            NonWindows.SelectiveSamplingStart(traceIdHigh, traceIdLow);
        }
    }

    public static void SelectiveSamplingStop(ActivityTraceId traceId)
    {
        if (!TryParseTraceContext(traceId, out var traceIdHigh, out var traceIdLow))
        {
            return;
        }

        if (IsWindows)
        {
            Windows.SelectiveSamplingStop(traceIdHigh, traceIdLow);
        }
        else
        {
            NonWindows.SelectiveSamplingStop(traceIdHigh, traceIdLow);
        }
    }

    private static bool TryParseTraceContext(ActivityTraceId currentActivityTraceId, out ulong traceIdHigh, out ulong traceIdLow)
    {
        traceIdLow = 0;
        traceIdHigh = 0;
        var hexTraceId = currentActivityTraceId.ToHexString();
#if NET
        return ulong.TryParse(hexTraceId.AsSpan(0, 16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdHigh) &&
               ulong.TryParse(hexTraceId.AsSpan(16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdLow);
#else
        return ulong.TryParse(hexTraceId.Substring(0, 16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdHigh) &&
               ulong.TryParse(hexTraceId.Substring(16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdLow);
#endif
    }

    private static bool TryParseSpanContext(Activity currentActivity, out ulong traceIdHigh, out ulong traceIdLow, out ulong spanId)
    {
        traceIdLow = 0;
        traceIdHigh = 0;
        spanId = 0;
        var hexTraceId = currentActivity.TraceId.ToHexString();
#if NET
        return ulong.TryParse(hexTraceId.AsSpan(0, 16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdHigh) &&
               ulong.TryParse(hexTraceId.AsSpan(16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdLow) &&
               ulong.TryParse(currentActivity.SpanId.ToHexString(), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out spanId);
#else
        return ulong.TryParse(hexTraceId.Substring(0, 16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdHigh) &&
               ulong.TryParse(hexTraceId.Substring(16), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out traceIdLow) &&
               ulong.TryParse(currentActivity.SpanId.ToHexString(), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out spanId);

#endif
    }

    // the "dll" extension is required on .NET Framework
    // and optional on .NET Core
    private static class Windows
    {
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern int RegisterCallTargetDefinitions([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition2[] methodArrays, int size, uint enabledCategories);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void AddInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void AddDerivedInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void AddInterfaceInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

#if NETFRAMEWORK
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll", CallingConvention = CallingConvention.Winapi)]
        public static extern SafeWaitHandle GetContinuousProfilerReaderMutex();

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll", CallingConvention = CallingConvention.Winapi)]
        public static extern void ShutdownContinuousProfiler();

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void SetSqlClientNetFxILRewriteEnabled(bool enabled);
#endif

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll", CallingConvention = CallingConvention.Winapi)]
        public static extern RuntimeSamplerApplyResult ApplyContinuousProfilerConfiguration(
            ref RuntimeSamplerConfiguration configuration,
            RuntimeSamplerAuthority authority,
            ref RuntimeSamplerState state);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll", CallingConvention = CallingConvention.Winapi)]
        public static extern RuntimeSamplerStateQueryResult GetContinuousProfilerState(ref RuntimeSamplerState state);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll", CallingConvention = CallingConvention.Winapi)]
        public static extern int ContinuousProfilerReadThreadSamplesV2(int len, byte[] buf, out uint samplingInterval);

#if NET
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern int ContinuousProfilerReadAllocationSamples(int len, byte[] buf);
#endif

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern int SelectiveSamplerReadThreadSamples(int len, byte[] buf);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void ContinuousProfilerSetNativeContext(ulong traceIdHigh, ulong traceIdLow, ulong spanId);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void ContinuousProfilerNotifySpanStopped(ulong traceIdHigh, ulong traceIdLow, ulong spanId);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void SelectiveSamplingStart(ulong traceIdHigh, ulong traceIdLow);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native.dll")]
        public static extern void SelectiveSamplingStop(ulong traceIdHigh, ulong traceIdLow);
    }

    // assume .NET Core if not running on Windows
    private static class NonWindows
    {
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern int RegisterCallTargetDefinitions([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition2[] methodArrays, int size, uint enabledCategories);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void AddInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void AddDerivedInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void AddInterfaceInstrumentations([MarshalAs(UnmanagedType.LPWStr)] string id, [In] NativeCallTargetDefinition[] methodArrays, int size);

#if NETFRAMEWORK
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void SetSqlClientNetFxILRewriteEnabled(bool enabled);
#endif

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native", CallingConvention = CallingConvention.Winapi)]
        public static extern RuntimeSamplerApplyResult ApplyContinuousProfilerConfiguration(
            ref RuntimeSamplerConfiguration configuration,
            RuntimeSamplerAuthority authority,
            ref RuntimeSamplerState state);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native", CallingConvention = CallingConvention.Winapi)]
        public static extern RuntimeSamplerStateQueryResult GetContinuousProfilerState(ref RuntimeSamplerState state);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native", CallingConvention = CallingConvention.Winapi)]
        public static extern int ContinuousProfilerReadThreadSamplesV2(int len, byte[] buf, out uint samplingInterval);

#if NET
        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern int ContinuousProfilerReadAllocationSamples(int len, byte[] buf);
#endif

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern int SelectiveSamplerReadThreadSamples(int len, byte[] buf);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void ContinuousProfilerSetNativeContext(ulong traceIdHigh, ulong traceIdLow, ulong spanId);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void ContinuousProfilerNotifySpanStopped(ulong traceIdHigh, ulong traceIdLow, ulong spanId);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void SelectiveSamplingStart(ulong traceIdHigh, ulong traceIdLow);

        [DefaultDllImportSearchPaths(DllImportSearchPath.SafeDirectories)]
        [DllImport("OpenTelemetry.AutoInstrumentation.Native")]
        public static extern void SelectiveSamplingStop(ulong traceIdHigh, ulong traceIdLow);
    }
}
