// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using OpenTelemetry.AutoInstrumentation.DuckTyping;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Serilog.TraceContextInjection;

/// <summary>
/// Serilog enricher that adds the trace context of the current activity to log events.
/// </summary>
internal class TraceContextEnricher
{
    internal const string TraceIdPropertyName = "TraceId";
    internal const string SpanIdPropertyName = "SpanId";
    internal const string TraceFlagsPropertyName = "TraceFlags";

    [DuckReverseMethod(ParameterTypeNames = ["Serilog.Events.LogEvent, Serilog", "Serilog.Core.ILogEventPropertyFactory, Serilog"])]
#pragma warning disable CA1822 // Method does not access instance data and can be marked as static. Needed for duck typing.
    public void Enrich(ILogEvent logEvent, ILogEventPropertyFactory propertyFactory)
#pragma warning restore CA1822 // Method does not access instance data and can be marked as static. Needed for duck typing.
    {
        var activity = Activity.Current;
        if (activity is null)
        {
            return;
        }

        logEvent.AddPropertyIfAbsent(propertyFactory.CreateProperty(TraceIdPropertyName, activity.TraceId.ToHexString(), false));
        logEvent.AddPropertyIfAbsent(propertyFactory.CreateProperty(SpanIdPropertyName, activity.SpanId.ToHexString(), false));
        logEvent.AddPropertyIfAbsent(propertyFactory.CreateProperty(TraceFlagsPropertyName, activity.Context.TraceFlags.W3CFormatActivityTraceFlags(), false));
    }
}
