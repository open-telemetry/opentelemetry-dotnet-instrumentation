// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections;
using System.Reflection;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Serilog.TraceContextInjection;
using OpenTelemetry.AutoInstrumentation.Logging;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Serilog.Bridge.Integrations;

/// <summary>
/// Serilog LoggerConfiguration integration.
/// </summary>
[InstrumentMethod(
    assemblyName: "Serilog",
    typeName: "Serilog.LoggerConfiguration",
    methodName: "CreateLogger",
    returnTypeName: "Serilog.Core.Logger",
    parameterTypeNames: [],
    minimumVersion: "2.0.0",
    maximumVersion: "4.*.*",
    integrationName: "Serilog",
    type: InstrumentationType.Log)]
public static class LoggerConfigurationIntegration
{
    private static readonly IOtelLogger Logger = OtelLogging.GetLogger();

    internal static CallTargetState OnMethodBegin<TTarget>(TTarget instance)
    {
        if (instance is null)
        {
            return CallTargetState.GetDefault();
        }

        try
        {
            // Serilog 3.1 and later store the trace context on LogEvent.
            if (instance.GetType().Assembly.GetType("Serilog.Events.LogEvent")?.GetProperty("TraceId") is null)
            {
                var enrichers = instance.DuckCast<ILoggerConfiguration>().Enrichers;
                enrichers.Add(new TraceContextEnricher().DuckImplement(enrichers.GetType().GetGenericArguments()[0]));
            }
        }
        catch (Exception e)
        {
            Logger.Debug(e, "Failed to add the Serilog trace context enricher.");
        }

        if (!Instrumentation.LogSettings.Value.EnableSerilogBridge)
        {
            return CallTargetState.GetDefault();
        }

        try
        {
            var loggerProviders = new List<ILoggerProviderCollection>();
            WalkSinks(instance, depth: 0, loggerProviders);

            var sinks = instance.DuckCast<ILoggerConfiguration>().LogEventSinks;
            var sink = new OpenTelemetrySerilogSink { LoggerProviders = loggerProviders };
            sinks.Add(sink.DuckImplement(sinks.GetType().GetGenericArguments()[0]));
        }
        catch (Exception e)
        {
            Logger.Debug(e, "Failed to add the Serilog bridge sink.");
        }

        return CallTargetState.GetDefault();
    }

    // Walks every field that holds a sink, so wrapper field names that differ per Serilog version do not matter.
    // A bridge sink found here was added by a sub-logger's CreateLogger call, which runs first, so it is disabled.
    private static void WalkSinks(object node, int depth, List<ILoggerProviderCollection> loggerProviders)
    {
        if (node is IDuckType { Instance: OpenTelemetrySerilogSink bridgeSink })
        {
            bridgeSink.Disabled = true;
            return;
        }

        var type = node.GetType();
        if (type.FullName is "Serilog.Extensions.Logging.LoggerProviderCollectionSink")
        {
            loggerProviders.Add(node.DuckCast<ILoggerProviderCollectionSink>().Providers);
            return;
        }

        // Bounds the walk when a sink graph has a cycle.
        if (depth > 10)
        {
            return;
        }

        for (var declaringType = type; declaringType != null; declaringType = declaringType.BaseType)
        {
            foreach (var field in declaringType.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
            {
                var value = field.GetValue(node);
                if (value is not null && IsSink(value.GetType()))
                {
                    WalkSinks(value, depth + 1, loggerProviders);
                }
                else if (value is IEnumerable items && IsSink(GetElementType(field.FieldType)))
                {
                    foreach (var item in items)
                    {
                        if (item is not null)
                        {
                            WalkSinks(item, depth + 1, loggerProviders);
                        }
                    }
                }
            }
        }
    }

    private static bool IsSink(Type? type)
    {
        return type is not null &&
               (type.Name is "ILogEventSink" ||
                type.GetInterfaces().Any(i => i.Name is "ILogEventSink"));
    }

    private static Type? GetElementType(Type type)
    {
        if (type.IsArray)
        {
            return type.GetElementType();
        }

        var enumerable = type.IsGenericType && type.GetGenericTypeDefinition() == typeof(IEnumerable<>)
            ? type
            : type.GetInterfaces().FirstOrDefault(i => i.IsGenericType && i.GetGenericTypeDefinition() == typeof(IEnumerable<>));
        return enumerable?.GetGenericArguments()[0];
    }
}
