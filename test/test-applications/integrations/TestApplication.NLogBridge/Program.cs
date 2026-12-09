// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using Microsoft.Extensions.Logging;
using NLog;
using NLog.Extensions.Logging;
using TestApplication.Shared;

namespace TestApplication.NLogBridge;

internal static class Program
{
    private static readonly ActivitySource Source = new("TestApplication.NLogBridge");

    private static void Main(string[] args)
    {
        ConsoleHelper.WriteSplashScreen(args);

        var logApiName = ArgumentHelper.GetRequiredArgument(args, "--api");
        switch (logApiName)
        {
            case "nlog":
                LogUsingNLogDirectly();
                break;
            case "ILogger":
                LogUsingILogger();
                break;
            default:
                throw new NotSupportedException($"{logApiName} is not supported.");
        }
    }

    private static void LogUsingILogger()
    {
        var l = LogManager.GetLogger("TestApplication.NLogBridge");
        l.Warn("Before logger factory is built.");

        using var loggerFactory = LoggerFactory.Create(builder =>
        {
            builder.AddProvider(new NLogLoggerProvider());
        });
        var logger = loggerFactory.CreateLogger(typeof(Program));

        LogInsideActiveScope(() => logger.LogHelloWorld("Hello", "world", DateTime.Now));

        var ex = GetException();
        logger.LogExceptionOccurred(ex);
    }

    private static void LogInsideActiveScope(Action action)
    {
        // Use ActivitySource to create a properly sampled activity
        // The auto-instrumentation sets up an ActivityListener that samples all activities
        using var activity = Source.StartActivity("ManuallyStarted", ActivityKind.Internal);
        action();
    }

    private static void LogUsingNLogDirectly()
    {
        var log = LogManager.GetLogger(typeof(Program).FullName!);

        LogInsideActiveScope(() => log.Info("{0}, {1} at {2:t}!", "Hello", "world", DateTime.Now));

        // Test the Logger.Log(Type wrapperType, LogEventInfo logEvent) overload
        // This exercises the 3-parameter WriteToTargets/WriteLogEventToTargets method
        LogInsideActiveScope(() => LogWithWrapperType(log, "Message via wrapperType overload"));

        var ex = GetException();
        log.Error(ex, "Exception occurred");

        LogInsideActiveScope(() => log.ForInfoEvent().Message("Message with an event property").Property("test_key", "test_value").Log());

        var loggerWithProperty = log.WithProperty("test_logger_key", "test_logger_value");
        loggerWithProperty.Info("Message from a logger with a property");
        LogWithWrapperType(loggerWithProperty, "Message from a logger with a property via wrapperType overload");
        loggerWithProperty.ForInfoEvent().Message("Message from a logger with the same event property").Property("test_logger_key", "test_value").Log();

        var customLogger = LogManager.LogFactory.GetLogger<CustomLogger>("TestApplication.NLogBridge.CustomLogger").WithProperty("test_logger_key", "test_logger_value");
        customLogger.Info("Message from a custom logger with a property");

        log.WithProperty("1", "Application property").ForInfoEvent().Message("{0} {1} with numeric properties", "Formatted", "Formatted").Property("0", "Application property").Property("00", "Application property").Property("2", "Application property").Log();

        log.Info("Message with a template property {test_template_key}", new TemplateValue());

        log.ForInfoEvent().Message("{0} with an application property", "Formatted").Property("RenderedMessage", "Application property").Property("renderedmessage", "Application property").Log();
        log.ForInfoEvent().Message("Plain with an application property").Property("RenderedMessage", "Application property").Log();

        log.ForErrorEvent().Message("Exception occurred with an application property").Exception(GetException()).Property("exception.message", "Application property").Log();
        log.ForErrorEvent().Message("Exception occurred with three application properties").Exception(GetException()).Property("exception.type", "Application type").Property("exception.message", "Application message").Property("exception.stacktrace", "Application stack trace").Log();
        log.WithProperty("exception.message", "Application property").Error(GetException(), "Exception occurred from a logger with an application property");
        log.ForWarnEvent().Message("Application property without an exception").Property("exception.message", "Application property").Log();
    }

    /// <summary>
    /// Logs a message using the Logger.Log(Type wrapperType, LogEventInfo logEvent) overload.
    /// This is used when creating custom logger wrappers.
    /// </summary>
    private static void LogWithWrapperType(Logger logger, string message)
    {
        var logEvent = LogEventInfo.Create(NLog.LogLevel.Info, logger.Name, message);
        logger.Log(typeof(Program), logEvent);
    }

    private static Exception GetException()
    {
        try
        {
            throw new InvalidOperationException("Example exception for testing");
        }
        catch (Exception ex)
        {
            return ex;
        }
    }

    private sealed class CustomLogger : Logger
    {
    }

    private sealed class TemplateValue
    {
        public override string ToString() => "test_template_value";
    }
}
