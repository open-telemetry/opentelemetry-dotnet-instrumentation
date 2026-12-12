// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms.Integrations;
using OpenTelemetry.Context.Propagation;

namespace OpenTelemetry.AutoInstrumentation.Tests;

public sealed class XmsInstrumentationTests : IDisposable
{
    private const string QueueName = "DEV.QUEUE.1";
    private const string QueueManagerIdProperty = "XMSC_WMQ_RESOLVED_QUEUE_MANAGER_ID";
    private const string QueueManagerIdAttribute = "ibm.mq.queue_manager.id";

    private readonly List<Activity> _stoppedActivities = [];
    private readonly ActivityListener _listener;
    private readonly TextMapPropagator _originalPropagator = Propagators.DefaultTextMapPropagator;

    public XmsInstrumentationTests()
    {
        // The default propagator is a no-op until the SDK sets one.
        Sdk.SetDefaultTextMapPropagator(new TraceContextPropagator());

        _listener = new ActivityListener
        {
            ShouldListenTo = static source => source.Name == "OpenTelemetry.AutoInstrumentation.Xms",
            Sample = static (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.AllDataAndRecorded,
            ActivityStopped = activity => _stoppedActivities.Add(activity)
        };
        ActivitySource.AddActivityListener(_listener);
    }

    public static TheoryData<string> ReceiveIntegrations => ["Receive", "ReceiveTimeout"];

    [Fact]
    public void SendStartsProducerActivityAndInjectsTraceContext()
    {
        var message = new TestMessage(new TestDestination(QueueName));

        using var activity = XmsInstrumentation.StartProducerActivity(message, message.JMSDestination, producerInstance: null);

        Assert.NotNull(activity);
        Assert.Equal(ActivityKind.Producer, activity.Kind);
        Assert.Equal($"send {QueueName}", activity.DisplayName);
        Assert.Equal("ibm.mq", activity.GetTagItem("messaging.system.name"));
        Assert.Equal("send", activity.GetTagItem("messaging.operation.name"));
        Assert.Equal("send", activity.GetTagItem("messaging.operation.type"));
        Assert.Equal(QueueName, activity.GetTagItem("messaging.destination.name"));
        Assert.Contains($"-{activity.SpanId.ToHexString()}-", message.Properties["traceparent"], StringComparison.Ordinal);
    }

    [Fact]
    public void SendEndsWithMessageIdAssignedBySend()
    {
        var message = new TestMessage(new TestDestination(QueueName));
        var activity = XmsInstrumentation.StartProducerActivity(message, message.JMSDestination, producerInstance: null);
        Assert.NotNull(activity);
        Assert.Null(activity.GetTagItem("messaging.message.id"));

        message.JMSMessageID = "ID:414d51";
        XmsInstrumentation.EnrichProducerActivityOnEnd(activity, message);
        XmsInstrumentation.EndActivity(activity, exception: null);

        Assert.Equal("ID:414d51", activity.GetTagItem("messaging.message.id"));
        Assert.True(activity.IsStopped);
    }

    [Fact]
    public void FailedSendRecordsErrorType()
    {
        var message = new TestMessage(new TestDestination(QueueName));
        var activity = XmsInstrumentation.StartProducerActivity(message, message.JMSDestination, producerInstance: null);
        Assert.NotNull(activity);
        Assert.Null(activity.GetTagItem("error.type"));

        XmsInstrumentation.EndActivity(activity, new InvalidOperationException("send failed"));

        Assert.Equal(typeof(InvalidOperationException).FullName, activity.GetTagItem("error.type"));
        Assert.Equal(ActivityStatusCode.Error, activity.Status);
    }

    [Theory]
    [MemberData(nameof(ReceiveIntegrations))]
    public void ReceiveStartsConsumerActivityLinkedToProducer(string integration)
    {
        var message = new TestMessage(new TestDestination(QueueName)) { JMSMessageID = "ID:414d51" };
        var producerActivity = XmsInstrumentation.StartProducerActivity(message, message.JMSDestination, producerInstance: null);
        Assert.NotNull(producerActivity);
        XmsInstrumentation.EndActivity(producerActivity, exception: null);
        _stoppedActivities.Clear();

        InvokeReceiveIntegration(integration, message);

        var consumerActivity = Assert.Single(_stoppedActivities);
        Assert.Equal(ActivityKind.Consumer, consumerActivity.Kind);
        Assert.Equal($"receive {QueueName}", consumerActivity.DisplayName);
        Assert.Equal("ibm.mq", consumerActivity.GetTagItem("messaging.system.name"));
        Assert.Equal("receive", consumerActivity.GetTagItem("messaging.operation.name"));
        Assert.Equal("receive", consumerActivity.GetTagItem("messaging.operation.type"));
        Assert.Equal(QueueName, consumerActivity.GetTagItem("messaging.destination.name"));
        Assert.Equal("ID:414d51", consumerActivity.GetTagItem("messaging.message.id"));
        Assert.Equal(default, consumerActivity.ParentSpanId);
        var link = Assert.Single(consumerActivity.Links);
        Assert.Equal(producerActivity.TraceId, link.Context.TraceId);
        Assert.Equal(producerActivity.SpanId, link.Context.SpanId);
    }

    [Theory]
    [MemberData(nameof(ReceiveIntegrations))]
    public void ReceiveWithoutMessageDoesNotStartActivity(string integration)
    {
        InvokeReceiveIntegration(integration, message: null);

        Assert.Empty(_stoppedActivities);
    }

    [Fact]
    public void QueueManagerIdIsReadFromConnectionPropertyAndTrimmed()
    {
        using var activity = StartProducerActivity();
        var connection = new TestPropertyContext(QueueManagerIdProperty, "QM1_2026-12-08_10.00.00    ");

        XmsInstrumentation.SetQueueManagerIdTag(activity, connection);

        Assert.Equal("QM1_2026-12-08_10.00.00", activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void QueueManagerIdIsReadAgainForEachSpan()
    {
        var connection = new TestPropertyContext(QueueManagerIdProperty, "QM1_2026-12-08_10.00.00");
        using var first = StartProducerActivity();
        XmsInstrumentation.SetQueueManagerIdTag(first, connection);

        // After an automatic reconnect the client can land on another queue manager.
        connection.Properties[QueueManagerIdProperty] = "QM2_2026-12-08_10.05.00";
        using var second = StartProducerActivity();
        XmsInstrumentation.SetQueueManagerIdTag(second, connection);

        Assert.Equal("QM1_2026-12-08_10.00.00", first.GetTagItem(QueueManagerIdAttribute));
        Assert.Equal("QM2_2026-12-08_10.05.00", second.GetTagItem(QueueManagerIdAttribute));
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("   ")]
    public void QueueManagerIdIsNotSetWhenValueIsMissing(string? value)
    {
        using var activity = StartProducerActivity();
        var connection = new TestPropertyContext();
        if (value is not null)
        {
            connection.Properties[QueueManagerIdProperty] = value;
        }

        XmsInstrumentation.SetQueueManagerIdTag(activity, connection);

        Assert.Null(activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void QueueManagerIdIsNotSetForInstanceThatIsNotAPropertyContext()
    {
        using var activity = StartProducerActivity();

        XmsInstrumentation.SetQueueManagerIdTag(activity, new object());
        XmsInstrumentation.SetQueueManagerIdTag(activity, null);
        XmsInstrumentation.SetQueueManagerIdTag(null, new TestPropertyContext(QueueManagerIdProperty, "QM1_2026-12-08_10.00.00"));

        Assert.Null(activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void QueueManagerIdIsNotSetByDefault()
    {
        // Setting it requires OTEL_DOTNET_AUTO_XMS_EXPERIMENTAL_SPAN_ATTRIBUTES, which is off by default.
        using var activity = StartProducerActivity();
        var connection = new TestPropertyContext(QueueManagerIdProperty, "QM1_2026-12-08_10.00.00");

        XmsInstrumentation.SetQueueManagerId(activity, connection);

        Assert.Null(activity.GetTagItem(QueueManagerIdAttribute));
    }

    public void Dispose()
    {
        _listener.Dispose();
        Sdk.SetDefaultTextMapPropagator(_originalPropagator);
        GC.SuppressFinalize(this);
    }

    private static Activity StartProducerActivity()
    {
        var message = new TestMessage(new TestDestination(QueueName));
        var activity = XmsInstrumentation.StartProducerActivity(message, message.JMSDestination, producerInstance: null);
        Assert.NotNull(activity);
        return activity;
    }

    private static void InvokeReceiveIntegration(string integration, TestMessage? message)
    {
        var consumer = new object();

        // These are the same calls the profiler makes for Receive(), ReceiveNoWait() and Receive(long).
        if (integration == "ReceiveTimeout")
        {
            var state = ConsumerReceiveTimeoutIntegration.OnMethodBegin(consumer, 1000);
            ConsumerReceiveTimeoutIntegration.OnMethodEnd(consumer, message, exception: null, in state);
        }
        else
        {
            var state = ConsumerReceiveIntegration.OnMethodBegin(consumer);
            ConsumerReceiveIntegration.OnMethodEnd(consumer, message, exception: null, in state);
        }
    }

    private sealed class TestPropertyContext : IXmsPropertyContext
    {
        public TestPropertyContext()
        {
        }

        public TestPropertyContext(string name, string value)
        {
            Properties[name] = value;
        }

        public Dictionary<string, string> Properties { get; } = [];

        public bool PropertyExists(string name) => Properties.ContainsKey(name);

        public string? GetStringProperty(string name) => Properties.TryGetValue(name, out var value) ? value : null;
    }

    private sealed class TestDestination(string name)
    {
        public string Name { get; } = name;
    }

    private sealed class TestMessage(TestDestination destination) : IXmsMessage
    {
        public Dictionary<string, string> Properties { get; } = [];

        public string? JMSMessageID { get; set; }

        public string? JMSCorrelationID { get; set; }

        public object? JMSDestination { get; } = destination;

        public void SetStringProperty(string name, string value) => Properties[name] = value;

        public bool PropertyExists(string name) => Properties.ContainsKey(name);

        public string? GetStringProperty(string name) => Properties.TryGetValue(name, out var value) ? value : null;
    }
}
