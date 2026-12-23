// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Globalization;
using System.Text.RegularExpressions;
using Google.Protobuf;
using IntegrationTests.Helpers;
using OpenTelemetry.Proto.Logs.V1;

namespace IntegrationTests;

public class Log4NetBridgeTests : TestHelper
{
    public Log4NetBridgeTests(ITestOutputHelper output)
        : base("Log4NetBridge", output)
    {
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughLog4NetBridge_WhenLog4NetIsUsedDirectlyForLogging(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        // Logged in scope of an activity
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0}, {1} at {2:t}!") &&
            VerifyTraceContext(logRecord) &&
            logRecord is { SeverityText: "INFO", SeverityNumber: SeverityNumber.Info } &&
            VerifyAttributes(logRecord) &&
            VerifyRenderedMessageAttribute(logRecord, "Application property") &&
            logRecord.Attributes.Count == 5,
            "Expected Info record.");

        // Logged with exception
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred") &&
            logRecord is { SeverityText: "ERROR", SeverityNumber: SeverityNumber.Error } &&
            VerifyExceptionAttributes(logRecord) &&
            VerifyRenderedMessageAttribute(logRecord, "Application property") &&
            logRecord.Attributes.Count == 5,
            "Expected Error record.");

        // An application property takes precedence over the exception value with the same key
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred with an application property") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application property") &&
            VerifyExceptionTypeAndStackTrace(logRecord) &&
            logRecord.Attributes.Count == 5,
            "Expected Error record with the application property replacing the exception message.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred with three application properties") &&
            VerifyStringAttribute(logRecord, "exception.type", "Application type") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application message") &&
            VerifyStringAttribute(logRecord, "exception.stacktrace", "Application stack trace") &&
            logRecord.Attributes.Count == 5,
            "Expected Error record with the application properties replacing all exception attributes.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Application property without an exception") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application property") &&
            logRecord.Attributes.Count == 3,
            "Expected Warn record with the application property.");

        // Keys that differ only in case are distinct, so the exception message stays
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred with a differently cased application property") &&
            VerifyStringAttribute(logRecord, "exception.message", "Example exception for testing") &&
            VerifyStringAttribute(logRecord, "Exception.Message", "Application property") &&
            VerifyExceptionTypeAndStackTrace(logRecord) &&
            logRecord.Attributes.Count == 6,
            "Expected Error record with the exception message and the differently cased application property.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api log4net"
        });

        AssertStandardOutputExpectations(standardOutput);

        collector.AssertExpectations();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughLog4NetBridgeWithRenderedMessage_WhenFormattedMessageIsIncluded(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0}, {1} at {2:t}!") &&
            VerifyAttributes(logRecord) &&
            VerifyRenderedMessageAttribute(logRecord, "Hello, world at") &&
            logRecord.Attributes.Count == 5,
            "Expected Info record with the rendered message replacing the application property.");

        // A call without a format has no rendered message, so the application property stays.
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred") &&
            VerifyExceptionAttributes(logRecord) &&
            VerifyRenderedMessageAttribute(logRecord, "Application property") &&
            logRecord.Attributes.Count == 5,
            "Expected Error record with the application property.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "true");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_INCLUDE_FORMATTED_MESSAGE", "true");

        RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api log4net"
        });

        collector.AssertExpectations();
    }

#if NET
    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughILoggerBridge_WhenLog4NetIsUsedAsILoggerAppenderForLogging(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        // Logged in scope of an activity
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{hello}, {world} at {time:t}!") &&
            VerifyTraceContext(logRecord) &&
            logRecord is { SeverityText: "Information", SeverityNumber: SeverityNumber.Info } &&
            // 0 : "Hello"
            // 1 : "world"
            // 2 : timestamp
            logRecord.Attributes.Count == 3,
            "Expected Info record.");

        // Logged with exception
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred") &&
            // OtlpLogExporter adds exception related attributes (ConsoleExporter doesn't show them)
            logRecord is { SeverityText: "Error", SeverityNumber: SeverityNumber.Error } &&
            VerifyExceptionAttributes(logRecord) &&
            logRecord.Attributes.Count == 3,
            "Expected Error record.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api ILogger"
        });

        AssertStandardOutputExpectations(standardOutput);

        collector.AssertExpectations();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public async Task SubmitLogs_ThroughILoggerBridge_WhenLog4NetIsUsedAsILoggerAppenderForLogging_WithoutDuplicates(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        collector.ExpectCollected(records => records.Count == 3, "App logs should be exported once.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api ILogger"
        });

        AssertStandardOutputExpectations(standardOutput);

        // wait for fixed amount of time for logs to be collected before asserting
        await Task.Delay(TimeSpan.FromSeconds(5)).ConfigureAwait(true);

        collector.AssertCollected();
    }

#endif

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public void CaptureLoggerProvider_IsCalledOnce_WithBridgeProviderThatPluginCanFlush(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);
        collector.Expect(logRecord => VerifyBody(logRecord, "Flushed by plugin."), "Expected record exported by ForceFlush.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "true");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_PLUGINS", "TestApplication.Log4NetBridge.LoggerProviderPlugin, TestApplication.Log4NetBridge, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null");

        // Prevent scheduled exports, so the record can only be exported by the plugin's ForceFlush.
        SetEnvironmentVariable("OTEL_BLRP_SCHEDULE_DELAY", "3600000");

        using var process = StartTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api log4net-flush"
        });
        using var helper = new ProcessHelper(process);
        try
        {
            collector.AssertExpectations();
        }
        finally
        {
            // Killing the application skips the export on shutdown.
            if (process != null && !process.HasExited)
            {
                process.Kill();
                process.WaitForExit();
            }

            helper.Drain();
            Output.WriteResult(helper);
        }

        Assert.Single(Regex.Matches(helper.StandardOutput, Regex.Escape("LoggerProviderPlugin.CaptureLoggerProvider() invoked.")));
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.log4net), MemberType = typeof(LibraryVersion))]
    public void TraceContext_IsInjectedIntoCurrentLog4NetLogsDestination(string packageVersion)
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_LOG4NET_BRIDGE", "false");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api log4net"
        });

        var regex = new Regex(@"INFO  TestApplication\.Log4NetBridge\.Program - Hello, world at \d{2}\:\d{2}\! span_id=[a-f0-9]{16} trace_id=[a-f0-9]{32} trace_flags=03");
        var output = standardOutput;
        Assert.Matches(regex, output);
        Assert.Contains("ERROR TestApplication.Log4NetBridge.Program - Exception occurred span_id=(null) trace_id=(null) trace_flags=(null)", output, StringComparison.Ordinal);
    }

    private static bool VerifyAttributes(LogRecord logRecord)
    {
        var firstArgAttribute = logRecord.Attributes.SingleOrDefault(value => value.Key == "0");
        var secondArgAttribute = logRecord.Attributes.SingleOrDefault(value => value.Key == "1");
        var customAttribute = logRecord.Attributes.SingleOrDefault(value => value.Key == "test_key");
        return firstArgAttribute?.Value.StringValue == "Hello" &&
               secondArgAttribute?.Value.StringValue == "world" &&
               logRecord.Attributes.Count(value => value.Key == "2") == 1 &&
               customAttribute?.Value.StringValue == "test_value";
    }

    private static bool VerifyRenderedMessageAttribute(LogRecord logRecord, string expectedValuePrefix)
    {
        return logRecord.Attributes.Count(value => value.Key == "log4net.rendered_message") == 1 &&
               logRecord.Attributes.Single(value => value.Key == "log4net.rendered_message").Value.StringValue.StartsWith(expectedValuePrefix, StringComparison.Ordinal);
    }

    private static bool VerifyStringAttribute(LogRecord logRecord, string key, string expectedValue)
    {
        return logRecord.Attributes.Count(value => value.Key == key) == 1 &&
               logRecord.Attributes.Single(value => value.Key == key).Value.StringValue == expectedValue;
    }

    private static bool VerifyExceptionTypeAndStackTrace(LogRecord logRecord)
    {
        // The SDK records Exception.GetType().Name, not the fully-qualified name.
        return VerifyStringAttribute(logRecord, "exception.type", "InvalidOperationException") &&
               logRecord.Attributes.Count(value => value.Key == "exception.stacktrace") == 1 &&
               logRecord.Attributes.Single(value => value.Key == "exception.stacktrace").Value.StringValue.StartsWith("System.InvalidOperationException: Example exception for testing", StringComparison.Ordinal);
    }

    private static bool VerifyTraceContext(LogRecord logRecord)
    {
        return logRecord.TraceId != ByteString.Empty &&
               logRecord.SpanId != ByteString.Empty &&
               logRecord.Flags != 0;
    }

    private static void AssertStandardOutputExpectations(string standardOutput)
    {
        Assert.Contains("INFO  TestApplication.Log4NetBridge.Program - Hello, world at", standardOutput, StringComparison.Ordinal);
        Assert.Contains("ERROR TestApplication.Log4NetBridge.Program - Exception occurred", standardOutput, StringComparison.Ordinal);
    }

    private static bool VerifyBody(LogRecord logRecord, string expectedBody)
    {
        return Convert.ToString(logRecord.Body, CultureInfo.InvariantCulture) == $"{{ \"stringValue\": \"{expectedBody}\" }}";
    }

    private static bool VerifyExceptionAttributes(LogRecord logRecord)
    {
        return logRecord.Attributes.Count(value => value.Key == "exception.stacktrace") == 1 &&
               logRecord.Attributes.Count(value => value.Key == "exception.message") == 1 &&
               logRecord.Attributes.Count(value => value.Key == "exception.type") == 1;
    }
}
