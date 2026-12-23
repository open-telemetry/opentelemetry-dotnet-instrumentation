// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using IntegrationTests.Helpers;
using OpenTelemetry.Proto.Trace.V1;

namespace IntegrationTests;

// Shares the IBM MQ container with the XMS tests, which run one after the other in this collection.
[Collection(XmsCollectionFixture.Name)]
public class WmqTests : TestHelper
{
    private const string SendOperationAttributeValue = "send";
    private const string ReceiveOperationAttributeValue = "receive";
    private const string MessagingSystemAttributeName = "messaging.system.name";
    private const string MessagingOperationNameAttributeName = "messaging.operation.name";
    private const string MessagingOperationTypeAttributeName = "messaging.operation.type";
    private const string MessagingDestinationAttributeName = "messaging.destination.name";
    private const string MessagingMessageIdAttributeName = "messaging.message.id";
    private const string QueueManagerIdAttributeName = "ibm.mq.queue_manager.id";
    private const string IbmMqMessagingSystemAttributeValue = "ibm.mq";
    private const string WmqInstrumentationScopeName = "OpenTelemetry.AutoInstrumentation.Wmq";

    // Queue manager name set by XmsFixture. The queue manager id is "<name>_<creation date and time>".
    private const string QueueManagerIdPrefix = "QM1_";

    // Pre-provisioned by the IBM MQ developer image's default configuration; not created by this test.
    private const string QueueName = "DEV.QUEUE.1";
    private const string Put1QueueName = "DEV.QUEUE.2";

    private readonly XmsFixture _mq;

    public WmqTests(ITestOutputHelper testOutputHelper, XmsFixture mq)
        : base("Wmq", testOutputHelper)
    {
        _mq = mq;
    }

    [SkippableTheory]
    [Trait("Category", "EndToEnd")]
    [Trait("Containers", "Linux")]
    [MemberData(nameof(LibraryVersion.Wmq), MemberType = typeof(LibraryVersion))]
    public void SubmitsTraces(string packageVersion)
    {
        _mq.SkipIfUnsupportedPlatform();

        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);

        collector.Expect(
            WmqInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Producer && ValidateSpan(span, QueueName, SendOperationAttributeValue),
            "MQQueue.Put to the queue.");
        collector.Expect(
            WmqInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Consumer && ValidateSpan(span, QueueName, ReceiveOperationAttributeValue),
            "MQQueue.Get from the queue.");
        collector.Expect(
            WmqInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Producer && ValidateSpan(span, Put1QueueName, SendOperationAttributeValue),
            "MQQueueManager.Put, which is an MQPUT1.");
        collector.Expect(
            WmqInstrumentationScopeName,
            VersionHelper.AutoInstrumentationVersion,
            span => span.Kind == Span.Types.SpanKind.Consumer && ValidateSpan(span, Put1QueueName, ReceiveOperationAttributeValue),
            "MQQueue.Get of the MQPUT1 message.");

        collector.ExpectCollected(ValidatePropagation);

        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_WMQ_EXPERIMENTAL_SPAN_ATTRIBUTES", "true");

        RunTestApplication(new TestSettings
        {
            PackageVersion = packageVersion,
            Arguments = $"--wmq {_mq.Port} --queue {QueueName} --put1-queue {Put1QueueName}"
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
               messageId?.StartsWith("ID:", StringComparison.Ordinal) == true &&
               queueManagerId?.StartsWith(QueueManagerIdPrefix, StringComparison.Ordinal) == true &&
               span.Name == $"{operationName} {destinationName}";
    }

    private static bool ValidatePropagation(ICollection<MockSpansCollector.Collected> collectedSpans)
    {
        return ConsumerLinksToProducer(collectedSpans, QueueName) &&
               ConsumerLinksToProducer(collectedSpans, Put1QueueName);
    }

    private static bool ConsumerLinksToProducer(ICollection<MockSpansCollector.Collected> collectedSpans, string destinationName)
    {
        var producerSpan = collectedSpans.SingleOrDefault(c => c.Span.Kind == Span.Types.SpanKind.Producer && c.Span.Name == $"{SendOperationAttributeValue} {destinationName}");
        var consumerSpan = collectedSpans.SingleOrDefault(c => c.Span.Kind == Span.Types.SpanKind.Consumer && c.Span.Name == $"{ReceiveOperationAttributeValue} {destinationName}");

        return producerSpan is not null &&
               consumerSpan is not null &&
               consumerSpan.Span.ParentSpanId.IsEmpty &&
               consumerSpan.Span.Links.Count == 1 &&
               consumerSpan.Span.Links[0].TraceId == producerSpan.Span.TraceId &&
               consumerSpan.Span.Links[0].SpanId == producerSpan.Span.SpanId;
    }
}
