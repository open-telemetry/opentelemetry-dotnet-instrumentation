// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Globalization;
using System.Text.RegularExpressions;
using Google.Protobuf;
using IntegrationTests.Helpers;
using OpenTelemetry.Proto.Logs.V1;

namespace IntegrationTests;

public class NLogBridgeTests : TestHelper
{
    public NLogBridgeTests(ITestOutputHelper output)
        : base("NLogBridge", output)
    {
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughNLogBridge_WhenNLogIsUsedDirectlyForLogging(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        // Logged in scope of an activity
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0}, {1} at {2:t}!") &&
            VerifyTraceContext(logRecord) &&
            logRecord is { SeverityText: "Info", SeverityNumber: SeverityNumber.Info } &&
            VerifyParameterAttributes(logRecord) &&
            logRecord.Attributes.Count == 3,
            "Expected Info record.");

        // Logged via Logger.Log(Type wrapperType, LogEventInfo logEvent) overload
        // This tests the 3-parameter WriteToTargets/WriteLogEventToTargets instrumentation
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message via wrapperType overload") &&
            VerifyTraceContext(logRecord) &&
            logRecord is { SeverityText: "Info", SeverityNumber: SeverityNumber.Info },
            "Expected Info record via wrapperType overload.");

        // Logged with exception
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred") &&
            logRecord is { SeverityText: "Error", SeverityNumber: SeverityNumber.Error } &&
            VerifyExceptionAttributes(logRecord) &&
            logRecord.Attributes.Count == 3,
            "Expected Error record.");

        // Logged in scope of an activity, the injected trace context properties are not attributes
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message with an event property") &&
            VerifyStringAttribute(logRecord, "test_key", "test_value") &&
            logRecord.Attributes.Count == 1,
            "Expected record with the event property.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message from a logger with a property") &&
            VerifyStringAttribute(logRecord, "test_logger_key", "test_logger_value") &&
            logRecord.Attributes.Count == 1,
            "Expected record with the logger property.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message from a logger with a property via wrapperType overload") &&
            VerifyStringAttribute(logRecord, "test_logger_key", "test_logger_value") &&
            logRecord.Attributes.Count == 1,
            "Expected record with the logger property via wrapperType overload.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message from a logger with the same event property") &&
            VerifyStringAttribute(logRecord, "test_logger_key", "test_value") &&
            logRecord.Attributes.Count == 1,
            "Expected record with the event property replacing the logger property.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Message from a custom logger with a property") &&
            VerifyStringAttribute(logRecord, "test_logger_key", "test_logger_value") &&
            logRecord.Attributes.Count == 1,
            "Expected record with the custom logger property.");

        // The argument replaces only the property with the same key
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0} {1} with numeric properties") &&
            VerifyStringAttribute(logRecord, "0", "Formatted") &&
            VerifyStringAttribute(logRecord, "1", "Formatted") &&
            VerifyStringAttribute(logRecord, "00", "Application property") &&
            VerifyStringAttribute(logRecord, "2", "Application property") &&
            logRecord.Attributes.Count == 4,
            "Expected record with the argument replacing the application property.");

        // NLog 6 on .NET pre-formats an object argument, so the body differs by version and the key identifies the record
        collector.Expect(
            logRecord =>
            VerifyStringAttribute(logRecord, "test_template_key", "test_template_value"),
            "Expected record with the template property.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0} with an application property") &&
            VerifyStringAttribute(logRecord, "RenderedMessage", "Application property") &&
            logRecord.Attributes.Count == 3,
            "Expected formatted record with the application property.");

        // An application property takes precedence over the exception value with the same key
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred with an application property") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application property") &&
            VerifyExceptionTypeAndStackTrace(logRecord) &&
            logRecord.Attributes.Count == 3,
            "Expected Error record with the application property replacing the exception message.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred with three application properties") &&
            VerifyStringAttribute(logRecord, "exception.type", "Application type") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application message") &&
            VerifyStringAttribute(logRecord, "exception.stacktrace", "Application stack trace") &&
            logRecord.Attributes.Count == 3,
            "Expected Error record with the application properties replacing all exception attributes.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Exception occurred from a logger with an application property") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application property") &&
            VerifyExceptionTypeAndStackTrace(logRecord) &&
            logRecord.Attributes.Count == 3,
            "Expected Error record with the logger property replacing the exception message.");

        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Application property without an exception") &&
            VerifyStringAttribute(logRecord, "exception.message", "Application property") &&
            logRecord.Attributes.Count == 1,
            "Expected Warn record with the application property.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api nlog"
        });

        AssertStandardOutputExpectations(standardOutput);

        collector.AssertExpectations();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughNLogBridgeWithRenderedMessage_WhenFormattedMessageIsIncluded(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        // Keys that differ only in case are distinct, so only the exact match is replaced
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "{0} with an application property") &&
            VerifyStringAttribute(logRecord, "RenderedMessage", "Formatted with an application property") &&
            VerifyStringAttribute(logRecord, "renderedmessage", "Application property") &&
            logRecord.Attributes.Count == 3,
            "Expected formatted record with the rendered message replacing the application property.");

        // A call without parameters has no rendered message, so the application property stays.
        collector.Expect(
            logRecord =>
            VerifyBody(logRecord, "Plain with an application property") &&
            VerifyStringAttribute(logRecord, "RenderedMessage", "Application property") &&
            logRecord.Attributes.Count == 1,
            "Expected plain record with the application property.");

        // NLog 6 on .NET pre-formats an object argument, so the body differs by version and the key identifies the record
        collector.Expect(
            logRecord =>
            VerifyStringAttribute(logRecord, "test_template_key", "test_template_value"),
            "Expected record with the template property.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "true");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_INCLUDE_FORMATTED_MESSAGE", "true");

        RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api nlog"
        });

        collector.AssertExpectations();
    }

#if NET
    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughILoggerBridge_WhenNLogIsUsedAsILoggerProviderForLogging(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        // Logged in scope of an activity
        // When using ILogger with NLog as provider, logs go through ILogger bridge
        // ILogger uses "Information" for Info level, not "Info"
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
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api ILogger"
        });

        AssertStandardOutputExpectations(standardOutput, expectWrapperTypeMessage: false);

        collector.AssertExpectations();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public async Task SubmitLogs_ThroughILoggerBridge_WhenNLogIsUsedAsILoggerProviderForLogging_WithoutDuplicates(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        collector.ExpectCollected(records => records.Count == 3, "App logs should be exported once.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api ILogger"
        });

        AssertStandardOutputExpectations(standardOutput, expectWrapperTypeMessage: false);

        // wait for fixed amount of time for logs to be collected before asserting
        await Task.Delay(TimeSpan.FromSeconds(5)).ConfigureAwait(true);

        collector.AssertCollected();
    }

#endif

    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public void TraceContext_IsInjectedIntoCurrentNLogLogsDestination(string packageVersion)
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "false");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api nlog"
        });

        var regex = new Regex(@"INFO  TestApplication\.NLogBridge\.Program - Hello, world at \d{1,2}\:\d{2}(\s*[AP]M)?\!  TraceId=[a-f0-9]{32} SpanId=[a-f0-9]{16} TraceFlags=03");
        var output = standardOutput;
        Assert.Matches(regex, output);
        Assert.Contains("ERROR  TestApplication.NLogBridge.Program - Exception occurred", output, StringComparison.Ordinal);
        Assert.Contains("TraceId=", output, StringComparison.Ordinal);
        Assert.Contains("SpanId=", output, StringComparison.Ordinal);
        Assert.Contains("TraceFlags=", output, StringComparison.Ordinal);
    }

    private static bool VerifyParameterAttributes(LogRecord logRecord)
    {
        var firstArgAttribute = logRecord.Attributes.SingleOrDefault(value => value.Key == "0");
        var secondArgAttribute = logRecord.Attributes.SingleOrDefault(value => value.Key == "1");
        return firstArgAttribute?.Value.StringValue == "Hello" &&
               secondArgAttribute?.Value.StringValue == "world" &&
               logRecord.Attributes.Count(value => value.Key == "2") == 1;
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

    private static void AssertStandardOutputExpectations(string standardOutput, bool expectWrapperTypeMessage = true)
    {
        Assert.Contains("INFO  TestApplication.NLogBridge.Program - Hello, world at", standardOutput, StringComparison.Ordinal);
        if (expectWrapperTypeMessage)
        {
            Assert.Contains("INFO  TestApplication.NLogBridge.Program - Message via wrapperType overload", standardOutput, StringComparison.Ordinal);
        }

        Assert.Contains("ERROR  TestApplication.NLogBridge.Program - Exception occurred", standardOutput, StringComparison.Ordinal);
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
