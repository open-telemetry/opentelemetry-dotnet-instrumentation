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

#if NET
    [Theory]
    [Trait("Category", "EndToEnd")]
    [MemberData(nameof(LibraryVersion.NLog), MemberType = typeof(LibraryVersion))]
    public void SubmitLogs_ThroughILoggerBridge_WhenNLogIsUsedAsILoggerProviderForLogging(string packageVersion)
    {
        using var collector = new MockLogsCollector(Output);
        SetExporter(collector);

        collector.ExpectCollected(
            records =>
            {
                var warningCount = records.Count(logRecord => VerifyBody(logRecord, "Before logger factory is built."));

                // ILogger emits Information as the severity text for the record logged inside an activity.
                var informationCount = records.Count(logRecord =>
                    VerifyBody(logRecord, "{hello}, {world} at {time:t}!") &&
                    VerifyTraceContext(logRecord) &&
                    logRecord is { SeverityText: "Information", SeverityNumber: SeverityNumber.Info } &&
                    logRecord.Attributes.Count == 3);

                // The OTLP exporter adds exception attributes.
                var errorCount = records.Count(logRecord =>
                    VerifyBody(logRecord, "Exception occurred") &&
                    logRecord is { SeverityText: "Error", SeverityNumber: SeverityNumber.Error } &&
                    VerifyExceptionAttributes(logRecord) &&
                    logRecord.Attributes.Count == 3);

                return records.Count == 3 && warningCount == 1 && informationCount == 1 && errorCount == 1;
            },
            "Expected one warning before the logger factory is built, one correlated Information record, and one Error record with exception attributes.");

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGS_ENABLE_NLOG_BRIDGE", "true");

        var (standardOutput, _, _) = RunTestApplication(new()
        {
            PackageVersion = packageVersion,
            Arguments = "--api ILogger"
        });

        AssertStandardOutputExpectations(standardOutput, expectWrapperTypeMessage: false);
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
