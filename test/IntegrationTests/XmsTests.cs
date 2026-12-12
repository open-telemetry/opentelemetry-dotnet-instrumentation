// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using IntegrationTests.Helpers;
using OpenTelemetry.Proto.Trace.V1;

namespace IntegrationTests;

[Collection(XmsCollectionFixture.Name)]
public class XmsTests : TestHelper
{
    private const string SendOperationAttributeValue = "send";
    private const string ReceiveOperationAttributeValue = "receive";
    private const string ProcessOperationAttributeValue = "process";
    private const string MessagingSystemAttributeName = "messaging.system.name";
    private const string MessagingOperationNameAttributeName = "messaging.operation.name";
    private const string MessagingOperationTypeAttributeName = "messaging.operation.type";
    private const string MessagingDestinationAttributeName = "messaging.destination.name";
    private const string MessagingMessageIdAttributeName = "messaging.message.id";
    private const string QueueManagerIdAttributeName = "ibm.mq.queue_manager.id";
    private const string IbmMqMessagingSystemAttributeValue = "ibm.mq";
    private const string XmsInstrumentationScopeName = "OpenTelemetry.AutoInstrumentation.Xms";
    private const string WmqInstrumentationScopeName = "OpenTelemetry.AutoInstrumentation.Wmq";

    // Queue manager name set by XmsFixture. The queue manager id is "<name>_<creation date and time>".
    private const string QueueManagerIdPrefix = "QM1_";

    // Pre-provisioned by the IBM MQ developer image's default configuration; not created by this test.
    private const string SyncQueueName = "DEV.QUEUE.1";
    private const string AsyncQueueName = "DEV.QUEUE.2";

    private readonly XmsFixture _xms;

    public XmsTests(ITestOutputHelper testOutputHelper, XmsFixture xms)
        : base("Xms", testOutputHelper)
    {
        _xms = xms;
    }

    [SkippableTheory]
    [Trait("Category", "EndToEnd")]
    [Trait("Containers", "Linux")]
    [MemberData(nameof(LibraryVersion.Xms), MemberType = typeof(LibraryVersion))]
    public void SubmitsTraces(string packageVersion)
    {
        _xms.SkipIfUnsupportedPlatform();

        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);

        collector.Expect(
            XmsInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Producer && ValidateSpan(span, SyncQueueName, SendOperationAttributeValue),
            "Publish to the synchronous-receive queue.");
        collector.Expect(
            XmsInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Consumer && ValidateSpan(span, SyncQueueName, ReceiveOperationAttributeValue),
            "Synchronous receive from the queue.");
        collector.Expect(
            XmsInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Producer && ValidateSpan(span, AsyncQueueName, SendOperationAttributeValue),
            "Publish to the asynchronous-delivery queue.");
        collector.Expect(
            XmsInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Consumer && ValidateSpan(span, AsyncQueueName, ProcessOperationAttributeValue),
            "Asynchronous delivery from the queue via a registered MessageListener.");

        collector.ExpectCollected(ValidatePropagation);

        // XMS sends and receives through the IBM MQ classes, which are instrumented too (the Wmq integration).
        // Those calls are part of the XMS spans, so they must not produce spans of their own.
        collector.ExpectAllCollected(collected => collected.All(c => c.Scope.Name != WmqInstrumentationScopeName));

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_XMS_EXPERIMENTAL_SPAN_ATTRIBUTES", "true");

        RunTestApplication(new TestSettings
        {
            PackageVersion = packageVersion,
            Arguments = $"--xms {_xms.Port} --sync-queue {SyncQueueName} --async-queue {AsyncQueueName}"
        });

        collector.AssertExpectations();
    }

    private static bool ValidateSpan(Span span, string destinationName, string operationName)
    {
        var messagingSystem = span.Attributes.SingleOrDefault(kv => kv.Key == MessagingSystemAttributeName)?.Value.StringValue;
        var messagingOperationName = span.Attributes.SingleOrDefault(kv => kv.Key == MessagingOperationNameAttributeName)?.Value.StringValue;
        var messagingOperationType = span.Attributes.SingleOrDefault(kv => kv.Key == MessagingOperationTypeAttributeName)?.Value.StringValue;
        var destination = span.Attributes.SingleOrDefault(kv => kv.Key == MessagingDestinationAttributeName)?.Value.StringValue;
        var messageId = span.Attributes.SingleOrDefault(kv => kv.Key == MessagingMessageIdAttributeName)?.Value.StringValue;
        var queueManagerId = span.Attributes.SingleOrDefault(kv => kv.Key == QueueManagerIdAttributeName)?.Value.StringValue;

        return messagingSystem == IbmMqMessagingSystemAttributeValue &&
               messagingOperationName == operationName &&
               messagingOperationType == operationName &&
               destination == destinationName &&
               !string.IsNullOrEmpty(messageId) &&
               queueManagerId?.StartsWith(QueueManagerIdPrefix, StringComparison.Ordinal) == true &&
               span.Name == $"{operationName} {destinationName}";
    }

    private static bool ValidatePropagation(ICollection<MockSpansCollector.Collected> collectedSpans)
    {
        return ConsumerLinksToProducer(collectedSpans, SyncQueueName, ReceiveOperationAttributeValue) &&
               ConsumerLinksToProducer(collectedSpans, AsyncQueueName, ProcessOperationAttributeValue);
    }

    private static bool ConsumerLinksToProducer(ICollection<MockSpansCollector.Collected> collectedSpans, string destinationName, string consumerOperationName)
    {
        var producerSpan = collectedSpans.SingleOrDefault(c => c.Span.Kind == Span.Types.SpanKind.Producer && c.Span.Name == $"{SendOperationAttributeValue} {destinationName}");
        var consumerSpan = collectedSpans.SingleOrDefault(c => c.Span.Kind == Span.Types.SpanKind.Consumer && c.Span.Name == $"{consumerOperationName} {destinationName}");

        return producerSpan is not null &&
               consumerSpan is not null &&
               consumerSpan.Span.ParentSpanId.IsEmpty &&
               consumerSpan.Span.Links.Count == 1 &&
               consumerSpan.Span.Links[0].TraceId == producerSpan.Span.TraceId &&
               consumerSpan.Span.Links[0].SpanId == producerSpan.Span.SpanId;
    }
}
