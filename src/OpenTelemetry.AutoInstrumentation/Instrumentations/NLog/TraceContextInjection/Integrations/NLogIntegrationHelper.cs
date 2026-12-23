// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.NLog.Bridge;
#if NET
using OpenTelemetry.AutoInstrumentation.Logger;
using OpenTelemetry.AutoInstrumentation.Logging;
#endif

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.NLog.TraceContextInjection.Integrations;

/// <summary>
/// Shared helper for NLog integrations.
/// Provides common functionality for trace context injection and bridge forwarding.
/// </summary>
internal static class NLogIntegrationHelper
{
#if NET
    private static readonly IOtelLogger Logger = OtelLogging.GetLogger();

    private static int _warningLogged;
#endif

    /// <summary>
    /// Handles trace context injection and bridge forwarding for NLog log events.
    /// </summary>
    /// <param name="logger">The NLog Logger that writes the event.</param>
    /// <param name="logEvent">The NLog LogEventInfo being logged.</param>
    /// <returns>A CallTargetState (unused).</returns>
    internal static CallTargetState OnMethodBegin<TTarget>(TTarget logger, object logEvent)
    {
        // Duck cast to get properties for trace context injection
        if (logEvent.TryDuckCast<ILogEventInfoProperties>(out var propsEvent))
        {
            var current = Activity.Current;
            if (current != null && propsEvent.Properties != null)
            {
                propsEvent.Properties[LogsTraceContextInjectionConstants.TraceIdPropertyName] = current.TraceId.ToHexString();
                propsEvent.Properties[LogsTraceContextInjectionConstants.SpanIdPropertyName] = current.SpanId.ToHexString();
                propsEvent.Properties[LogsTraceContextInjectionConstants.TraceFlagsPropertyName] = current.Context.TraceFlags.W3CFormatActivityTraceFlags();
            }
        }

        // Forward to OpenTelemetry bridge if enabled
#if NET
        if (LoggerInitializer.IsInitializedAtLeastOnce)
        {
            if (Interlocked.Exchange(ref _warningLogged, 1) == default)
            {
                Logger.Warning("Disabling NLog bridge due to ILogger bridge initialization.");
            }

            return CallTargetState.GetDefault();
        }
#endif

        if (Instrumentation.LogSettings.Value.EnableNLogBridge)
        {
            // Duck cast to the full ILoggingEvent struct for the bridge
            if (logEvent.TryDuckCast<ILoggingEvent>(out var duckLogEvent))
            {
                // TTarget is NLog.Logger, which declares the private field. The runtime type of a custom logger does not expose it.
                var loggerProperties = DuckType.CreateCache<ILoggerProperties>.GetProxy(typeof(TTarget)) is { Success: true } proxyResult
                    ? proxyResult.CreateInstance<ILoggerProperties>(logger).ContextProperties
                    : null;
                OpenTelemetryNLogConverter.Instance.WriteLogEvent(duckLogEvent, loggerProperties);
            }
        }

        return CallTargetState.GetDefault();
    }
}
