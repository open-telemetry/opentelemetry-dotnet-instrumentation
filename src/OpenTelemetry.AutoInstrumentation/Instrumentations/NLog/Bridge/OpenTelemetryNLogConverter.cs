// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections.Concurrent;
using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.NLog.TraceContextInjection;
using OpenTelemetry.AutoInstrumentation.Logging;
using OpenTelemetry.Logs;
#if NET
using OpenTelemetry.AutoInstrumentation.Logger;  // Only needed for LoggerInitializer
#endif
using Exception = System.Exception;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.NLog.Bridge;

/// <summary>
/// Converts NLog LogEventInfo into OpenTelemetry LogRecords.
/// </summary>
internal class OpenTelemetryNLogConverter
{
    private const int TraceOrdinal = 0;
    private const int DebugOrdinal = 1;
    private const int InfoOrdinal = 2;
    private const int WarnOrdinal = 3;
    private const int ErrorOrdinal = 4;
    private const int FatalOrdinal = 5;
    private const int OffOrdinal = 6;

    private static readonly IOtelLogger Logger = OtelLogging.GetLogger();
    private static readonly Lazy<OpenTelemetryNLogConverter> InstanceField = new(InitializeTarget, true);

    private readonly Func<string?, object?>? _getLoggerFactory;
    private readonly ConcurrentDictionary<string, object> _loggers = new(StringComparer.Ordinal);

#if NET
    private int _warningLogged;
#endif

    private OpenTelemetryNLogConverter(LoggerProvider loggerProvider)
    {
        _getLoggerFactory = CreateGetLoggerDelegate(loggerProvider);
    }

    public static OpenTelemetryNLogConverter Instance => InstanceField.Value;

    [DuckReverseMethod]
    public string Name { get; set; } = nameof(OpenTelemetryNLogConverter);

    public void WriteLogEvent(ILoggingEvent loggingEvent, object? loggerProperties)
    {
        if (Sdk.SuppressInstrumentation || loggingEvent.Level.Ordinal == OffOrdinal)
        {
            return;
        }

        var emitter = OpenTelemetryLogHelpers.LogEmitter;
        if (emitter == null)
        {
            return;
        }

#if NET
        if (LoggerInitializer.IsInitializedAtLeastOnce)
        {
            if (Interlocked.Exchange(ref _warningLogged, 1) != default)
            {
                return;
            }

            Logger.Warning("Disabling NLog bridge due to ILogger bridge initialization.");
            return;
        }
#endif

        var logger = GetLogger(loggingEvent.LoggerName);
        var logEmitter = OpenTelemetryLogHelpers.LogEmitter;
        if (logEmitter is null || logger is null)
        {
            return;
        }

        var mappedLogLevel = MapLogLevel(loggingEvent.Level.Ordinal);

        string? messageTemplate = null;
        string? formattedMessage = null;
        object?[]? parameters = null;
        var messageObject = loggingEvent.Message;
        if (loggingEvent.Parameters is { Length: > 0 })
        {
            messageTemplate = messageObject?.ToString();
            parameters = loggingEvent.Parameters;
        }

        if (messageTemplate is not null && Instrumentation.LogSettings.Value.IncludeFormattedMessage)
        {
            formattedMessage = loggingEvent.FormattedMessage;
        }

        var exception = loggingEvent.Exception;
        var properties = LogExceptionAttributes.ApplyPropertyPrecedence(ref exception, GetProperties(loggingEvent, loggerProperties, parameters?.Length ?? 0, formattedMessage is not null));

        logEmitter(
            logger,
            messageTemplate ?? loggingEvent.FormattedMessage,
            loggingEvent.TimeStamp,
            loggingEvent.Level.Name,
            mappedLogLevel,
            exception,
            properties,
            Activity.Current,
            parameters,
            formattedMessage);
    }

    internal static int MapLogLevel(int levelOrdinal)
    {
        return levelOrdinal switch
        {
            FatalOrdinal => 21,
            ErrorOrdinal => 17,
            WarnOrdinal => 13,
            InfoOrdinal => 9,
            DebugOrdinal => 5,
            TraceOrdinal => 1,
            _ => 1
        };
    }

    private static List<KeyValuePair<string, object?>>? GetProperties(ILoggingEvent loggingEvent, object? loggerProperties, int argumentCount, bool skipRenderedMessage)
    {
        var result = new List<KeyValuePair<string, object?>>();

        try
        {
            // LogEventInfo.Properties is IDictionary<object, object> in NLog 5 and 6.
            if (loggingEvent.Properties is IDictionary<object, object?> properties)
            {
                foreach (var property in properties)
                {
                    if (property.Key is string key && !EvaluateFilterCondition(key, argumentCount, skipRenderedMessage))
                    {
                        result.Add(new KeyValuePair<string, object?>(key, property.Value));
                    }
                }

                // NLog copies these into the event later, inside the intercepted method, and an event property with the same key wins.
                if (loggerProperties is IEnumerable<KeyValuePair<string, object?>> contextProperties)
                {
                    foreach (var property in contextProperties)
                    {
                        if (!properties.ContainsKey(property.Key) && !EvaluateFilterCondition(property.Key, argumentCount, skipRenderedMessage))
                        {
                            result.Add(property);
                        }
                    }
                }
            }
        }
        catch (Exception ex)
        {
            Logger.Debug($"Failed to get event properties: {ex.Message}");
        }

        return result.Count > 0 ? result : null;
    }

    private static bool EvaluateFilterCondition(string key, int argumentCount, bool skipRenderedMessage)
    {
        return key.StartsWith("NLog.", StringComparison.Ordinal) ||
               key.StartsWith("nlog:", StringComparison.Ordinal) ||
               key == LogsTraceContextInjectionConstants.SpanIdPropertyName ||
               key == LogsTraceContextInjectionConstants.TraceIdPropertyName ||
               key == LogsTraceContextInjectionConstants.TraceFlagsPropertyName ||
               (skipRenderedMessage && key == "RenderedMessage") ||
               // Arguments are added as attributes with their index as the key.
               (int.TryParse(key, NumberStyles.None, CultureInfo.InvariantCulture, out var index) &&
                index < argumentCount &&
                key == index.ToString(CultureInfo.InvariantCulture));
    }

    private static Func<string?, object?>? CreateGetLoggerDelegate(LoggerProvider loggerProvider)
    {
        try
        {
            var methodInfo = typeof(LoggerProvider)
                .GetMethod("GetLogger", BindingFlags.NonPublic | BindingFlags.Instance, null, [typeof(string)], null)!;
#if  NET
            return methodInfo.CreateDelegate<Func<string?, object?>>(loggerProvider);
#else
            return (Func<string?, object?>)methodInfo.CreateDelegate(typeof(Func<string?, object?>), loggerProvider);
#endif
        }
        catch (Exception e)
        {
            Logger.Error(e, "Failed to create logger factory delegate.");
            return null;
        }
    }

    private static OpenTelemetryNLogConverter InitializeTarget()
    {
        return new OpenTelemetryNLogConverter(Instrumentation.LoggerProvider!);
    }

    private object? GetLogger(string? loggerName)
    {
        if (_getLoggerFactory is null)
        {
            return null;
        }

        var name = loggerName ?? string.Empty;
        if (_loggers.TryGetValue(name, out var logger))
        {
            return logger;
        }

        if (_loggers.Count < 100)
        {
            return _loggers.GetOrAdd(name, _getLoggerFactory!);
        }

        return _getLoggerFactory(name);
    }
}
