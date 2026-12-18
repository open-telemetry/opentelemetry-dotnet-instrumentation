// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections;
using System.Diagnostics;
using System.Reflection;
using System.Reflection.Emit;
using IBM.WMQ;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;
using OpenTelemetry.Context.Propagation;

namespace OpenTelemetry.AutoInstrumentation.Tests;

public sealed class WmqInstrumentationTests : IDisposable
{
    private const string QueueName = "DEV.QUEUE.1";
    private const string QueueManagerIdAttribute = "ibm.mq.queue_manager.id";
    private const int BrowseFirst = 0x10;

    private readonly List<Activity> _stoppedActivities = [];
    private readonly ActivityListener _listener;
    private readonly TextMapPropagator _originalPropagator = Propagators.DefaultTextMapPropagator;

    public WmqInstrumentationTests()
    {
        // The default propagator is a no-op until the SDK sets one.
        Sdk.SetDefaultTextMapPropagator(new TraceContextPropagator());

        _listener = new ActivityListener
        {
            ShouldListenTo = static source => source.Name == "OpenTelemetry.AutoInstrumentation.Wmq",
            Sample = static (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.AllDataAndRecorded,
            ActivityStopped = activity => _stoppedActivities.Add(activity)
        };
        ActivitySource.AddActivityListener(_listener);
    }

    [Fact]
    public void PutStartsProducerActivityAndInjectsTraceContext()
    {
        var message = new TestMessage();

        using var activity = WmqInstrumentation.StartProducerActivity(message, QueueName);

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
    public void PutWithoutDestinationNameIsNamedAfterTheOperation()
    {
        using var activity = WmqInstrumentation.StartProducerActivity(new TestMessage(), destination: null);

        Assert.NotNull(activity);
        Assert.Equal("send", activity.DisplayName);
        Assert.Null(activity.GetTagItem("messaging.destination.name"));
    }

    [Fact]
    public void PutEndsWithMessageIdAssignedByTheQueueManager()
    {
        var message = new TestMessage();
        var activity = WmqInstrumentation.StartProducerActivity(message, QueueName);
        Assert.NotNull(activity);
        Assert.Null(activity.GetTagItem("messaging.message.id"));

        message.MessageId = Id(0x41, 0x4d, 0x51);
        WmqInstrumentation.EndProducerActivity(activity, message, queueManager: null, exception: null);

        Assert.Equal("ID:414d51000000000000000000000000000000000000000000", activity.GetTagItem("messaging.message.id"));
        Assert.Null(activity.GetTagItem("messaging.message.conversation_id"));
        Assert.True(activity.IsStopped);
    }

    [Fact]
    public void FailedPutRecordsMqReasonCodeAsErrorType()
    {
        var activity = WmqInstrumentation.StartProducerActivity(new TestMessage(), QueueName);
        Assert.NotNull(activity);

        WmqInstrumentation.EndProducerActivity(activity, messageState: null, queueManager: null, new MQException("MQRC_Q_FULL"));

        Assert.Equal("MQRC_Q_FULL", activity.GetTagItem("error.type"));
        Assert.Equal(ActivityStatusCode.Error, activity.Status);
    }

    [Fact]
    public void FailedPutRecordsExceptionTypeAsErrorTypeForOtherExceptions()
    {
        var activity = WmqInstrumentation.StartProducerActivity(new TestMessage(), QueueName);
        Assert.NotNull(activity);

        WmqInstrumentation.EndProducerActivity(activity, messageState: null, queueManager: null, new InvalidOperationException("boom"));

        Assert.Equal(typeof(InvalidOperationException).FullName, activity.GetTagItem("error.type"));
    }

    [Fact]
    public void GetStartsConsumerActivityLinkedToProducer()
    {
        var message = new TestMessage { MessageId = Id(0x01), CorrelationId = Id(0x02) };
        var producerActivity = WmqInstrumentation.StartProducerActivity(message, QueueName);
        Assert.NotNull(producerActivity);
        WmqInstrumentation.EndProducerActivity(producerActivity, message, queueManager: null, exception: null);
        _stoppedActivities.Clear();

        WmqInstrumentation.TraceReceive(new TestQueue(QueueName), message, getOptions: null, exception: null, startTime: DateTimeOffset.UtcNow);

        var consumerActivity = Assert.Single(_stoppedActivities);
        Assert.Equal(ActivityKind.Consumer, consumerActivity.Kind);
        Assert.Equal($"receive {QueueName}", consumerActivity.DisplayName);
        Assert.Equal("ibm.mq", consumerActivity.GetTagItem("messaging.system.name"));
        Assert.Equal("receive", consumerActivity.GetTagItem("messaging.operation.name"));
        Assert.Equal("receive", consumerActivity.GetTagItem("messaging.operation.type"));
        Assert.Equal(QueueName, consumerActivity.GetTagItem("messaging.destination.name"));
        Assert.Equal("ID:010000000000000000000000000000000000000000000000", consumerActivity.GetTagItem("messaging.message.id"));
        Assert.Equal("ID:020000000000000000000000000000000000000000000000", consumerActivity.GetTagItem("messaging.message.conversation_id"));
        Assert.Null(consumerActivity.GetTagItem("ibm.mq.browse"));
        Assert.Equal(default, consumerActivity.ParentSpanId);
        var link = Assert.Single(consumerActivity.Links);
        Assert.Equal(producerActivity.TraceId, link.Context.TraceId);
        Assert.Equal(producerActivity.SpanId, link.Context.SpanId);
    }

    [Fact]
    public void GetSpanStartsWhenTheCallStarted()
    {
        var start = DateTimeOffset.UtcNow.AddSeconds(-2);

        WmqInstrumentation.TraceReceive(new TestQueue(QueueName), new TestMessage(), getOptions: null, exception: null, start);

        var activity = Assert.Single(_stoppedActivities);
        Assert.Equal(start.UtcDateTime, activity.StartTimeUtc);
        Assert.True(activity.Duration >= TimeSpan.FromSeconds(1));
    }

    [Fact]
    public void GetWithoutAMessageAvailableDoesNotStartActivity()
    {
        WmqInstrumentation.TraceReceive(new TestQueue(QueueName), new TestMessage(), getOptions: null, new MQException("MQRC_NO_MSG_AVAILABLE"), DateTimeOffset.UtcNow);

        Assert.Empty(_stoppedActivities);
    }

    [Fact]
    public void FailedGetRecordsMqReasonCodeAsErrorType()
    {
        WmqInstrumentation.TraceReceive(new TestQueue(QueueName), new TestMessage(), getOptions: null, new MQException("MQRC_GET_INHIBITED"), DateTimeOffset.UtcNow);

        var activity = Assert.Single(_stoppedActivities);
        Assert.Equal("MQRC_GET_INHIBITED", activity.GetTagItem("error.type"));
        Assert.Equal(ActivityStatusCode.Error, activity.Status);
        Assert.Empty(activity.Links);
    }

    [Theory]
    [InlineData(BrowseFirst, true)]
    [InlineData(0x20, true)]
    [InlineData(0x800, true)]
    [InlineData(0x1 | 0x4, false)]
    public void GetMarksBrowseOnlyForBrowseOptions(int options, bool browse)
    {
        WmqInstrumentation.TraceReceive(new TestQueue(QueueName), new TestMessage(), new TestGetOptions { Options = options }, exception: null, DateTimeOffset.UtcNow);

        var activity = Assert.Single(_stoppedActivities);
        Assert.Equal(browse ? true : null, activity.GetTagItem("ibm.mq.browse"));
    }

    [Fact]
    public void DestinationNameIsTrimmedAndTopicsHaveNone()
    {
        Assert.Equal(QueueName, WmqInstrumentation.ResolveDestinationName(new TestQueue(QueueName)));
        Assert.Null(WmqInstrumentation.ResolveDestinationName(new TestQueue(name: null)));
        Assert.Null(WmqInstrumentation.ResolveDestinationName(new object()));
        Assert.Null(WmqInstrumentation.ResolveDestinationName(null));
    }

    [Fact]
    public void QueueManagerIdIsReadAgainForEachSpanAndTrimmed()
    {
        var queueManager = new TestQueueManager { QueueManagerIdentifier = "QM1_2026-12-08_10.00.00".PadRight(48) };
        using var first = StartProducerActivity();
        WmqInstrumentation.SetQueueManagerIdTag(first, queueManager);

        // After an automatic reconnect the client can land on another queue manager.
        queueManager.QueueManagerIdentifier = "QM2_2026-12-08_10.05.00".PadRight(48);
        using var second = StartProducerActivity();
        WmqInstrumentation.SetQueueManagerIdTag(second, queueManager);

        Assert.Equal("QM1_2026-12-08_10.00.00", first.GetTagItem(QueueManagerIdAttribute));
        Assert.Equal("QM2_2026-12-08_10.05.00", second.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void QueueManagerIdIsFoundThroughTheDestination()
    {
        var queueManager = new TestQueueManager { QueueManagerIdentifier = "QM1_2026-12-08_10.00.00" };
        using var activity = StartProducerActivity();

        WmqInstrumentation.SetQueueManagerIdTag(activity, WmqInstrumentation.QueueManagerOf(new TestQueue(QueueName, queueManager)));

        Assert.Equal("QM1_2026-12-08_10.00.00", activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("   ")]
    public void QueueManagerIdIsNotSetWhenValueIsMissing(string? value)
    {
        using var activity = StartProducerActivity();

        WmqInstrumentation.SetQueueManagerIdTag(activity, new TestQueueManager { QueueManagerIdentifier = value });

        Assert.Null(activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void QueueManagerIdIsNotSetByDefault()
    {
        // Setting it requires OTEL_DOTNET_AUTO_WMQ_EXPERIMENTAL_SPAN_ATTRIBUTES, which is off by default.
        using var activity = StartProducerActivity();

        WmqInstrumentation.SetQueueManagerId(activity, new TestQueueManager { QueueManagerIdentifier = "QM1_2026-12-08_10.00.00" });

        Assert.Null(activity.GetTagItem(QueueManagerIdAttribute));
    }

    [Fact]
    public void IdIsNotReportedWhenUnset()
    {
        Assert.Null(WmqInstrumentation.FormatId(null));
        Assert.Null(WmqInstrumentation.FormatId(new byte[24]));
        Assert.Equal("ID:ff", WmqInstrumentation.FormatId([0xff]));
    }

    [Fact]
    public void CallsFromTheXmsClientAreRecognisedOncePerObject()
    {
        var queue = new TestQueue(QueueName);
        var xmsCaller = CreateXmsCaller();

        Assert.False(WmqInstrumentation.IsCalledByXms(new TestQueue(QueueName)));
        Assert.False(WmqInstrumentation.IsCalledByXms(null));
        Assert.True(xmsCaller(() => WmqInstrumentation.IsCalledByXms(queue)));

        // The answer is kept for the object, so a later call from elsewhere does not change it.
        Assert.True(WmqInstrumentation.IsCalledByXms(queue));
    }

    public void Dispose()
    {
        _listener.Dispose();
        Sdk.SetDefaultTextMapPropagator(_originalPropagator);
        GC.SuppressFinalize(this);
    }

    private static byte[] Id(params byte[] prefix)
    {
        var id = new byte[24];
        prefix.CopyTo(id, 0);
        return id;
    }

    private static Activity StartProducerActivity()
    {
        var activity = WmqInstrumentation.StartProducerActivity(new TestMessage(), QueueName);
        Assert.NotNull(activity);
        return activity;
    }

    // Builds a method in an assembly named like the XMS client that calls the delegate, as the XMS client does.
    private static Func<Func<bool>, bool> CreateXmsCaller()
    {
        var assembly = AssemblyBuilder.DefineDynamicAssembly(new AssemblyName("amqmxmsstd"), AssemblyBuilderAccess.Run);
        var type = assembly.DefineDynamicModule("amqmxmsstd").DefineType("FakeXmsCaller", TypeAttributes.Public);
        var method = type.DefineMethod("Call", MethodAttributes.Public | MethodAttributes.Static, typeof(bool), [typeof(Func<bool>)]);
        method.SetImplementationFlags(MethodImplAttributes.NoInlining);
        var il = method.GetILGenerator();
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Callvirt, typeof(Func<bool>).GetMethod("Invoke")!);
        il.Emit(OpCodes.Ret);

        var call = type.CreateType()!.GetMethod("Call")!;
        return callback => (bool)call.Invoke(null, [callback])!;
    }

    private sealed class TestGetOptions
    {
        public int Options { get; set; }
    }

    private sealed class TestQueueManager
    {
        public string? QueueManagerIdentifier { get; set; }
    }

    // The queue name lives in a protected field of the base class, as in IBM.WMQ.MQManagedObject.
    private abstract class TestManagedObject
    {
#pragma warning disable SA1401, CA1051, SA1307
        protected string? name;
#pragma warning restore SA1401, CA1051, SA1307
    }

    private sealed class TestQueue : TestManagedObject
    {
        public TestQueue(string? name, TestQueueManager? queueManager = null)
        {
            this.name = name?.PadRight(48);
            ConnectionReference = queueManager;
        }

        public TestQueueManager? ConnectionReference { get; }
    }

    private sealed class TestMessage : IMqMessage
    {
        public Dictionary<string, string> Properties { get; } = [];

        public byte[]? MessageId { get; set; } = new byte[24];

        public byte[]? CorrelationId { get; set; } = new byte[24];

        public void SetStringProperty(string name, string value) => Properties[name] = value;

        public string? GetStringProperty(string name) =>
            Properties.TryGetValue(name, out var value) ? value : throw new MQException("MQRC_PROPERTY_NOT_AVAILABLE");

        public IEnumerator GetPropertyNames(string name) =>
            Properties.Keys.Where(key => key == name).ToList().GetEnumerator();
    }
}
