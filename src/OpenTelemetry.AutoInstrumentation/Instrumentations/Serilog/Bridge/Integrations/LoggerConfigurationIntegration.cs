// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections;
using System.Reflection;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Logging;
using OpenTelemetry.Logs;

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
        if (!Instrumentation.LogSettings.Value.EnableSerilogBridge || instance is null)
        {
            return CallTargetState.GetDefault();
        }

        try
        {
            // Serilog rejects a second CreateLogger call, so the first logger must keep its bridge sink enabled.
            var sinks = instance.DuckCast<ILoggerConfiguration>().LogEventSinks;
            if (sinks.OfType<IDuckType>().Any(duckType => duckType.Instance is OpenTelemetrySerilogSink))
            {
                return CallTargetState.GetDefault();
            }

            var providerRoutes = new List<Func<int, bool>>();
            WalkSinks(instance, depth: 0, _ => true, providerRoutes);

            var sink = new OpenTelemetrySerilogSink { ProviderRoutes = providerRoutes };
            sinks.Add(sink.DuckImplement(sinks.GetType().GetGenericArguments()[0]));
        }
        catch (Exception e)
        {
            Logger.Debug(e, "Failed to add the Serilog bridge sink.");
        }

        return CallTargetState.GetDefault();
    }

    // Walks every field that holds a sink, because wrapper field names differ per Serilog version.
    // A bridge sink found here was added by a sub-logger's CreateLogger call, which runs first, so it is disabled.
    // forwards tells whether an event of a level reaches the node. It is null when the walk cannot tell.
    private static void WalkSinks(object node, int depth, Func<int, bool>? forwards, List<Func<int, bool>> providerRoutes)
    {
        if (node is IDuckType { Instance: OpenTelemetrySerilogSink bridgeSink })
        {
            bridgeSink.Disabled = true;
            return;
        }

        var type = node.GetType();
        if (forwards is { } forwardsToNode)
        {
            forwards = null;
            try
            {
                switch (type.FullName)
                {
                    case "Serilog.Extensions.Logging.LoggerProviderCollectionSink":
                        var loggerProviders = node.DuckCast<ILoggerProviderCollectionSink>().Providers;
                        providerRoutes.Add(level => forwardsToNode(level) && loggerProviders.Providers.OfType<OpenTelemetryLoggerProvider>().Any());
                        return;
                    case "Serilog.Core.Logger":
                        var logger = node.DuckCast<ILogger>();
                        forwards = level => forwardsToNode(level) && logger.IsEnabled(level);
                        break;
                    case "Serilog.Core.Sinks.RestrictedSink":
                        var levelSwitch = node.DuckCast<IRestrictedSink>().LevelSwitch;
                        forwards = level => forwardsToNode(level) && level >= levelSwitch.MinimumLevel;
                        break;
                    case "Serilog.LoggerConfiguration":
                    case "Serilog.Core.Sinks.SafeAggregateSink":
                    case "Serilog.Core.Sinks.SecondaryLoggerSink":
                    case "Serilog.Core.Sinks.OptionalInterfaceForwardingSink":
                        forwards = forwardsToNode;
                        break;
                }
            }
            catch (Exception e)
            {
                Logger.Debug(e, "Failed to read a route to the logger providers.");
            }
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

                // OptionalInterfaceForwardingSink (Serilog 4.1+) emits only to _sink. Its other field bypasses the level check.
                var fieldForwards = type.FullName is "Serilog.Core.Sinks.OptionalInterfaceForwardingSink" && field.Name is not "_sink" ? null : forwards;
                if (value is not null && IsSink(value.GetType()))
                {
                    WalkSinks(value, depth + 1, fieldForwards, providerRoutes);
                }
                else if (value is IEnumerable items && IsSink(GetElementType(field.FieldType)))
                {
                    foreach (var item in items)
                    {
                        if (item is not null)
                        {
                            WalkSinks(item, depth + 1, fieldForwards, providerRoutes);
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
