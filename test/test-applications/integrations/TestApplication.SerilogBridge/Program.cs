// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Globalization;
#if SERILOG_HOSTING
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
#endif
using Serilog;
#if SERILOG_HOSTING
using Serilog.Events;
using Serilog.Extensions.Logging;
#endif
using TestApplication.Shared;

namespace TestApplication.SerilogBridge;

internal static class Program
{
    private static readonly ActivitySource Source = new("TestApplication.SerilogBridge");
    private static readonly int[] Items = [1, 2, 3];
    private static readonly object[] Points = [new { X = 1 }, new { X = 2 }];

    private static void Main(string[] args)
    {
        ConsoleHelper.WriteSplashScreen(args);

        var mode = ArgumentHelper.GetRequiredArgument(args, "--mode");
        switch (mode)
        {
            case "direct":
                LogUsingSerilogDirectly();
                break;
            case "sub-logger":
                LogThroughSubLogger();
                break;
#if SERILOG_HOSTING
            case "use-serilog":
                LogUsingSerilogHosting();
                break;
            case "static-logger-write-to-providers":
                LogUsingStaticLoggerThatWritesToProviders();
                break;
#endif
            default:
                throw new NotSupportedException($"{mode} is not supported.");
        }
    }

    private static void LogUsingSerilogDirectly()
    {
        // A culture with a decimal comma, so that a culture-sensitive conversion is visible in the exported values.
        CultureInfo.CurrentCulture = new CultureInfo("de-DE");

        using var rootLogger = new LoggerConfiguration().MinimumLevel.Verbose().CreateLogger();
        var logger = rootLogger.ForContext(typeof(Program));

        using (Source.StartActivity("ManuallyStarted"))
        {
            logger.Information(
                "Hello {Name}, count {Count}, flag {Flag}, ratio {Ratio}, at {When}",
                "world",
                42,
                true,
                1.5,
                new DateTime(2026, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        }

        logger.Information("Structured {@Point} and {Items}", new { X = 1, Label = "origin" }, Items);
        logger.Information("Nested {@Points} and {@Levels}", Points, new { L2 = new { L3 = new { L4 = new { X = 1 } } } });
        logger.ForContext("serilog.rendered_message", "Application property").Warning("Logged outside of an activity");
        logger.Error(GetException(), "Exception occurred");
        logger.ForContext("exception.message", "Application property").Error(GetException(), "Exception occurred with an application property");
        logger
            .ForContext("exception.type", "Application type")
            .ForContext("exception.message", "Application message")
            .ForContext("exception.stacktrace", "Application stack trace")
            .Error(GetException(), "Exception occurred with three application properties");
        logger.ForContext("exception.message", "Application property").Warning("Application property without an exception");

        // Serilog 3.1+ stores the trace context in the event, so a replayed event keeps the context of its first write.
        var capturingSink = new CapturingSink();
        using (var capturingLogger = new LoggerConfiguration().WriteTo.Sink(capturingSink).CreateLogger())
        {
            using (Source.StartActivity("Captured"))
            {
                capturingLogger.Information("Replayed {Id}", 1);
            }

            capturingLogger.Information("Replayed {Id}", 2);
        }

        using (Source.StartActivity("Replaying"))
        {
            foreach (var logEvent in capturingSink.Events)
            {
                rootLogger.Write(logEvent);
            }
        }

        foreach (var logEvent in capturingSink.Events)
        {
            rootLogger.Write(logEvent);
        }

        var configuration = new LoggerConfiguration();
        using var firstLogger = configuration.CreateLogger();
        try
        {
            using var secondLogger = configuration.CreateLogger();
        }
        catch (InvalidOperationException)
        {
            // Serilog rejects a second CreateLogger call, and the first logger must continue to export.
            firstLogger.Information("Logged after a second CreateLogger call");
        }
    }

    private static void LogThroughSubLogger()
    {
        using var rootLogger = new LoggerConfiguration()
            .WriteTo.Logger(subLogger => subLogger.MinimumLevel.Verbose())
            .CreateLogger();

        rootLogger.Information("Logged through a root logger with a sub-logger");
    }

#if SERILOG_HOSTING
    private static void LogUsingSerilogHosting()
    {
        using (var host = Host.CreateDefaultBuilder()
                   .UseSerilog((_, configuration) => configuration.MinimumLevel.Verbose())
                   .Build())
        {
            var logger = host.Services.GetRequiredService<ILoggerFactory>().CreateLogger(typeof(Program));
            logger.LogThroughILogger("hosting");
            Log.Logger.Information("Logged through Serilog {Source}", "hosting");
        }

        Log.CloseAndFlush();
    }

    private static void LogUsingStaticLoggerThatWritesToProviders()
    {
        // The logger is created before the host, so CreateLogger runs before the ILogger bridge is active.
        using var providers = new LoggerProviderCollection();
        Log.Logger = new LoggerConfiguration().MinimumLevel.Verbose().WriteTo.Providers(providers).CreateLogger();

        // With the ILogger bridge on, the OpenTelemetry provider joins the providers only when the host creates the ILoggerFactory.
        var builder = Host.CreateApplicationBuilder();
        Log.Logger.Information("Logged through Serilog before the host is built");
        builder.Services.AddSerilog(providers: providers);

        using (var host = builder.Build())
        {
            var logger = host.Services.GetRequiredService<ILoggerFactory>().CreateLogger(typeof(Program));
            logger.LogThroughILogger("hosting");
            Log.Logger.Information("Logged through Serilog {Source}", "hosting");

            using var otherProviders = new LoggerProviderCollection();
            otherProviders.AddProvider(NullLoggerProvider.Instance);
            using var otherLogger = new LoggerConfiguration().WriteTo.Providers(otherProviders).CreateLogger();
            otherLogger.Information("Logged through Serilog to providers that the host does not use");

            // With the ILogger bridge on, only the middle collection holds the OpenTelemetry provider, so a check of the first or the last one misses it.
            using var lastProviders = new LoggerProviderCollection();
            lastProviders.AddProvider(NullLoggerProvider.Instance);
            using var threeProvidersLogger = new LoggerConfiguration().WriteTo.Providers(otherProviders).WriteTo.Providers(providers).WriteTo.Providers(lastProviders).CreateLogger();
            threeProvidersLogger.Information("Logged through Serilog to three provider collections");

            // The sub-logger forwards only the Error event to the providers.
            using var restrictedLogger = new LoggerConfiguration().WriteTo.Logger(subLogger => subLogger.MinimumLevel.Error().WriteTo.Providers(providers)).CreateLogger();
            restrictedLogger.Information("Logged through Serilog below the minimum level of the sub-logger");
            restrictedLogger.Error("Logged through Serilog at the minimum level of the sub-logger");

            // The sink itself is restricted, so only the Error event reaches the providers.
            using var restrictedSinkLogger = new LoggerConfiguration().WriteTo.Providers(providers, restrictedToMinimumLevel: LogEventLevel.Error).CreateLogger();
            restrictedSinkLogger.Information("Logged through Serilog below the minimum level of the sink");
            restrictedSinkLogger.Error("Logged through Serilog at the minimum level of the sink");

            // The sub-logger does not forward the Information event, but the other route to the providers does.
            using var twoRoutesLogger = new LoggerConfiguration().WriteTo.Logger(subLogger => subLogger.MinimumLevel.Error().WriteTo.Providers(providers)).WriteTo.Providers(providers).CreateLogger();
            twoRoutesLogger.Information("Logged through Serilog to a restricted and an unrestricted provider route");

            // The application adds its own OpenTelemetry provider.
            using var applicationServices = new ServiceCollection().AddLogging(logging => logging.AddOpenTelemetry()).BuildServiceProvider();
            using var applicationProviders = new LoggerProviderCollection();
            applicationProviders.AddProvider(applicationServices.GetRequiredService<ILoggerProvider>());
            using var applicationLogger = new LoggerConfiguration().WriteTo.Providers(applicationProviders).CreateLogger();
            applicationLogger.Information("Logged through Serilog to an application OpenTelemetry provider");
        }

        Log.CloseAndFlush();
    }
#endif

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
}
