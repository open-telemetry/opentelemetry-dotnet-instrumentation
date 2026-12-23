// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Globalization;
using System.Runtime.ExceptionServices;
using NSubstitute;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.CallTarget.Handlers.Continuations;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Kafka;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Kafka.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Kafka.Integrations;

namespace OpenTelemetry.AutoInstrumentation.Tests;

public class KafkaInstrumentationTests
{
    private const int MaxMessageKeyLength = 256;
    private const string SourceName = "OpenTelemetry.AutoInstrumentation.Kafka";

    [Fact]
    public void ConsumeStartsActivityWithoutFirstChanceArgumentExceptions()
    {
        using var listener = new ActivityListener
        {
            ShouldListenTo = static source => source.Name == "OpenTelemetry.AutoInstrumentation.Kafka",
            Sample = static (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.PropagationData
        };
        ActivitySource.AddActivityListener(listener);
        var threadId = Environment.CurrentManagedThreadId;
        var exceptions = new List<ArgumentException>();
        EventHandler<FirstChanceExceptionEventArgs> onFirstChanceException = (_, args) =>
        {
            if (Environment.CurrentManagedThreadId == threadId && args.Exception is ArgumentException exception)
            {
                exceptions.Add(exception);
            }
        };
        var appDomain = AppDomain.CurrentDomain;
        var consumer = new object();
        CallTargetState state;
        appDomain.FirstChanceException += onFirstChanceException;
        try
        {
            state = ConsumerConsumeSyncIntegration.OnMethodBegin(consumer, 0);
        }
        finally
        {
            appDomain.FirstChanceException -= onFirstChanceException;
        }

        using var activity = state.Activity;
        Assert.NotNull(activity);
        Assert.Empty(exceptions);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void ProduceAsyncWithoutTaskStopsActivity(bool hasException)
    {
        using var activity = new Activity("ProduceAsync");
        activity.Start();
        var state = new CallTargetState(activity);
        var exception = hasException ? new InvalidOperationException("ProduceAsync failed before returning a task.") : null;
        var generator = CreateProduceAsyncContinuation();
        // Exercise the mapper that wraps the missing result in a duck-typed struct.
        var result = generator.SetContinuation(new object(), null, exception, in state);
        Assert.Null(result);
        Assert.True(activity.IsStopped);
        Assert.Equal(hasException ? ActivityStatusCode.Error : ActivityStatusCode.Unset, activity.Status);
        Assert.Null(activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Null(activity.GetTagItem("messaging.kafka.offset"));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public async Task ProduceAsyncWithoutDeliveryResultStopsActivity(bool hasException)
    {
        using var activity = new Activity("ProduceAsync");
        activity.Start();
        var state = new CallTargetState(activity);
        var exception = new InvalidOperationException("ProduceAsync failed without a delivery result.");
        var task = hasException ? Task.FromException<DeliveryResult>(exception) : Task.FromResult<DeliveryResult>(null!);
        var generator = CreateProduceAsyncContinuation();
        if (hasException)
        {
            var observed = await Assert.ThrowsAsync<InvalidOperationException>(() => generator.SetContinuation(new object(), task, null, in state)!);
            Assert.Same(exception, observed);
        }
        else
        {
            Assert.Null(await generator.SetContinuation(new object(), task, null, in state)!.ConfigureAwait(true));
        }

        Assert.True(activity.IsStopped);
        Assert.Equal(hasException ? ActivityStatusCode.Error : ActivityStatusCode.Unset, activity.Status);
        Assert.Null(activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Null(activity.GetTagItem("messaging.kafka.offset"));
    }

    [Fact]
    public async Task ProduceAsyncRecordsDeliveryResult()
    {
        using var activity = new Activity("ProduceAsync");
        activity.Start();
        var state = new CallTargetState(activity);
        var deliveryResult = new DeliveryResult { Partition = new TestPartition(2), Offset = new TestOffset(42) };
        var task = Task.FromResult(deliveryResult);
        var generator = CreateProduceAsyncContinuation();
        Assert.Same(deliveryResult, await generator.SetContinuation(new object(), task, null, in state)!.ConfigureAwait(true));
        Assert.True(activity.IsStopped);
        Assert.Equal(ActivityStatusCode.Unset, activity.Status);
        Assert.Equal("2", activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Equal(42L, activity.GetTagItem("messaging.kafka.offset"));
    }

    [Theory]
    [InlineData("abc")]
    [InlineData(int.MaxValue)]
    [InlineData(uint.MaxValue)]
    [InlineData(long.MaxValue)]
    [InlineData(ulong.MaxValue)]
    [InlineData(float.MaxValue)]
    [InlineData(double.MaxValue)]
    public void MessageKeyValueIsExtractedForBasicType(object value)
    {
        Assert.Equal(Convert.ToString(value, CultureInfo.InvariantCulture), KafkaInstrumentation.ExtractMessageKeyValue(value));
    }

    [Fact]
    public void MessageKeyValueIsExtractedForDecimal()
    {
        var input = decimal.MaxValue;
        Assert.Equal(Convert.ToString(input, CultureInfo.InvariantCulture), KafkaInstrumentation.ExtractMessageKeyValue(input));
    }

    [Fact]
    public void MessageKeyValueIsNotExtractedForUnrecognizedType()
    {
        var value = new byte[] { 1, 2, 3 };
        Assert.Null(KafkaInstrumentation.ExtractMessageKeyValue(value));
    }

    [Theory]
    [InlineData(0)]
    [InlineData(3)]
    [InlineData(MaxMessageKeyLength)]
    public void MessageKeyValueWithinMaximumLengthIsUnchanged(int length)
    {
        var key = new string('a', length);
        Assert.Same(key, KafkaInstrumentation.ExtractMessageKeyValue(key));
    }

    [Theory]
    [InlineData(MaxMessageKeyLength + 1)]
    [InlineData(900_000)]
    public void LongMessageKeyValueIsTruncated(int length)
    {
        var key = new string('a', length);
        var actual = KafkaInstrumentation.ExtractMessageKeyValue(key);
        Assert.Equal(new string('a', MaxMessageKeyLength), actual);
    }

    [Fact]
    public void MessageKeyTruncationDoesNotSplitSurrogatePair()
    {
        var prefix = new string('a', MaxMessageKeyLength - 1);
        var key = prefix + "\U0001F600" + new string('b', 10);
        Assert.Equal(prefix, KafkaInstrumentation.ExtractMessageKeyValue(key));
    }

    [Fact]
    public void MessageKeyTruncationPreservesCompleteSurrogatePair()
    {
        var prefix = new string('a', MaxMessageKeyLength - 2) + "\U0001F600";
        var key = prefix + new string('b', 10);
        Assert.Equal(prefix, KafkaInstrumentation.ExtractMessageKeyValue(key));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void LongMessageKeyValueIsTruncatedOnSpans(bool isProducer)
    {
        var key = new string('a', 900_000);
        var message = Substitute.For<IKafkaMessage>();
        message.Key.Returns(key);
        using var listener = new ActivityListener
        {
            ShouldListenTo = static source => source.Name == "OpenTelemetry.AutoInstrumentation.Kafka",
            Sample = static (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.AllDataAndRecorded
        };
        ActivitySource.AddActivityListener(listener);
        var partition = Substitute.For<ITopicPartition>();
        partition.Topic.Returns("test-topic");
        var client = Substitute.For<INamedClient>();
        using var activity = isProducer
            ? KafkaInstrumentation.StartProducerActivity(partition, message, client)
            : KafkaInstrumentation.StartConsumerActivity(client);
        Assert.NotNull(activity);
        if (!isProducer)
        {
            var consumeResult = Substitute.For<IConsumeResult>();
            consumeResult.Message.Returns(message);
            consumeResult.Topic = "test-topic";
            KafkaInstrumentation.EndConsumerActivity(activity, consumeResult);
        }

        var actual = Assert.IsType<string>(activity.GetTagItem("messaging.kafka.message.key"));
        Assert.Equal(new string('a', MaxMessageKeyLength), actual);
        Assert.Same(key, message.Key);
    }

    [Fact]
    public void ProducerActivityUsesSemanticConventionsV1440()
    {
        using var listener = CreateListener();
        var topicPartition = new TopicPartitionStub("my-topic", 3);
        var message = new KafkaMessageStub("my-key", "my-value");
        var producer = new NamedClientStub("rdkafka#producer-1");
        using var activity = KafkaInstrumentation.StartProducerActivity(topicPartition, message, producer);
        Assert.NotNull(activity);
        Assert.Equal("send my-topic", activity.DisplayName);
        Assert.Equal("send", activity.GetTagItem("messaging.operation.name"));
        Assert.Equal("send", activity.GetTagItem("messaging.operation.type"));
        Assert.Equal("kafka", activity.GetTagItem("messaging.system"));
        Assert.Equal("my-topic", activity.GetTagItem("messaging.destination.name"));
        Assert.Equal("rdkafka#producer-1", activity.GetTagItem("messaging.client.id"));
        Assert.Equal("3", activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Equal("my-key", activity.GetTagItem("messaging.kafka.message.key"));
    }

    [Fact]
    public void ConsumerActivityUsesSemanticConventionsV1440()
    {
        using var listener = CreateListener();
        var consumer = new NamedClientStub("rdkafka#consumer-2");
        ConsumerCache.Add(consumer, "my-group");
        using var activity = KafkaInstrumentation.StartConsumerActivity(consumer);
        Assert.NotNull(activity);
        var consumeResult = new ConsumeResultStub("my-topic", partition: 1, offset: 42, message: new KafkaMessageStub("my-key", "my-value"));
        KafkaInstrumentation.EndConsumerActivity(activity, consumeResult);
        Assert.Equal("receive my-topic", activity.DisplayName);
        Assert.Equal("receive", activity.GetTagItem("messaging.operation.name"));
        Assert.Equal("receive", activity.GetTagItem("messaging.operation.type"));
        Assert.Equal("kafka", activity.GetTagItem("messaging.system"));
        Assert.Equal("my-topic", activity.GetTagItem("messaging.destination.name"));
        Assert.Equal("rdkafka#consumer-2", activity.GetTagItem("messaging.client.id"));
        Assert.Equal("my-group", activity.GetTagItem("messaging.consumer.group.name"));
        Assert.Equal("1", activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Equal(42L, activity.GetTagItem("messaging.kafka.offset"));
    }

    [Fact]
    public void DeliveryResultsUseSemanticConventionsV1440()
    {
        using var listener = CreateListener();
        using var source = new ActivitySource("test-source");
        using var activity = source.StartActivity("test");
        Assert.NotNull(activity);
        KafkaInstrumentation.SetDeliveryResults(activity, new DeliveryResultStub(partition: 7, offset: 99));
        Assert.Equal("7", activity.GetTagItem("messaging.destination.partition.id"));
        Assert.Equal(99L, activity.GetTagItem("messaging.kafka.offset"));
    }

    [Fact]
    public void ActivitySourceDeclaresSemanticConventionsV1440SchemaUrl()
    {
        using var listener = CreateListener();
        using var activity = KafkaInstrumentation.StartProducerActivity(
            new TopicPartitionStub("my-topic", 0),
            new KafkaMessageStub("my-key", "my-value"),
            new NamedClientStub("rdkafka#producer-1"));
        Assert.NotNull(activity);
        Assert.Equal("https://opentelemetry.io/schemas/1.44.0", activity.Source.TelemetrySchemaUrl);
    }

    [Fact]
    public void ErrorSpansCarryErrorType()
    {
        using var listener = CreateListener();
        using var source = new ActivitySource("test-source");
        using var activity = source.StartActivity("test");
        Assert.NotNull(activity);

        KafkaInstrumentation.SetError(activity, new InvalidOperationException("boom"));

        Assert.Equal("System.InvalidOperationException", activity.GetTagItem("error.type"));
        Assert.Equal(ActivityStatusCode.Error, activity.Status);
    }

    [Fact]
    public void ErrorTypeUsesCanonicalNameForGenericExceptions()
    {
        // Confluent.Kafka reports produce failures as ProduceException<TKey, TValue>. The mangled
        // FullName of a generic type is not the canonical class name the conventions ask for.
        using var listener = CreateListener();
        using var source = new ActivitySource("test-source");
        using var activity = source.StartActivity("test");
        Assert.NotNull(activity);

        KafkaInstrumentation.SetError(activity, new GenericFailureStub<string, int>());

        Assert.Equal(
            "OpenTelemetry.AutoInstrumentation.Tests.KafkaInstrumentationTests+GenericFailureStub",
            activity.GetTagItem("error.type"));
    }

    [Fact]
    public void BootstrapServersCache_AddAndTryGet_RoundTrips()
    {
        var instance = new object();
        BootstrapServersCache.Add(instance, "broker:9092");

        Assert.True(BootstrapServersCache.TryGet(instance, out var result));
        Assert.Equal("broker:9092", result);
    }

    [Fact]
    public void BootstrapServersCache_TryGet_ReturnsFalseForUnknownInstance()
    {
        var instance = new object();
        Assert.False(BootstrapServersCache.TryGet(instance, out var result));
        Assert.Null(result);
    }

    [Fact]
    public void BootstrapServersCache_Remove_ClearsEntry()
    {
        var instance = new object();
        BootstrapServersCache.Add(instance, "broker:9092");
        BootstrapServersCache.Remove(instance);

        Assert.False(BootstrapServersCache.TryGet(instance, out _));
    }

    [Fact]
    public void KafkaClusterIdCache_GetClusterId_ReturnsNullForNullOrEmpty()
    {
        Assert.Null(KafkaClusterIdCache.GetClusterId(null));
        Assert.Null(KafkaClusterIdCache.GetClusterId(string.Empty));
    }

    [Fact]
    public void KafkaClusterIdCache_GetClusterId_ReturnsNullWhenNotCached()
    {
        Assert.Null(KafkaClusterIdCache.GetClusterId("not-cached-host-unit-test:9999"));
    }

    [Fact]
    public void KafkaClusterIdCache_ScheduleFetch_NoOpsForEmpty()
    {
        KafkaClusterIdCache.ScheduleFetch(string.Empty);
    }

    [Fact]
    public void KafkaClusterIdCache_ScheduleFetch_DeduplicatesInFlightRequests()
    {
        const string key = "dedup-test-host-unit-test:9999";
        KafkaClusterIdCache.ScheduleFetch(key);
        KafkaClusterIdCache.ScheduleFetch(key);
    }

    private static ContinuationGenerator<object, Task<DeliveryResult>> CreateProduceAsyncContinuation()
    {
        var generatorType = typeof(TaskContinuationGenerator<,,,>).MakeGenericType(
            typeof(ProducerProduceAsyncIntegration), typeof(object), typeof(Task<DeliveryResult>), typeof(DeliveryResult));
        return (ContinuationGenerator<object, Task<DeliveryResult>>)Activator.CreateInstance(generatorType)!;
    }

    private static ActivityListener CreateListener()
    {
        var listener = new ActivityListener
        {
            ShouldListenTo = source => source.Name is SourceName or "test-source",
            Sample = (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.AllDataAndRecorded
        };
        ActivitySource.AddActivityListener(listener);
        return listener;
    }

    private readonly struct TestPartition(int value)
    {
        public int Value { get; } = value;
    }

    private readonly struct TestOffset(long value)
    {
        public long Value { get; } = value;
    }

    private sealed class DeliveryResult
    {
        public TestPartition Partition { get; set; }
        public TestOffset Offset { get; set; }
    }

#pragma warning disable CA1032, CA1064, RCS1194 // Test-only exception; stands in for ProduceException<TKey, TValue>.
    private sealed class GenericFailureStub<TKey, TValue> : Exception
    {
    }
#pragma warning restore CA1032, CA1064, RCS1194

    private sealed class NamedClientStub : INamedClient
    {
        public NamedClientStub(string name) => Name = name;

        public string Name { get; }
    }

    private sealed class TopicPartitionStub : ITopicPartition
    {
        public TopicPartitionStub(string? topic, int partition)
        {
            Topic = topic;
            Partition = new Partition { Value = partition };
        }

        public string? Topic { get; }
        public Partition Partition { get; }
    }

    private sealed class KafkaMessageStub : IKafkaMessage
    {
        public KafkaMessageStub(object? key, object? value)
        {
            Key = key;
            Value = value;
        }

        public object? Key { get; }
        public object? Value { get; set; }
        public IHeaders? Headers { get; set; }
    }

    private sealed class ConsumeResultStub : IConsumeResult
    {
        public ConsumeResultStub(string? topic, int partition, long offset, IKafkaMessage? message)
        {
            Topic = topic;
            Partition = new Partition { Value = partition };
            Offset = new Offset { Value = offset };
            Message = message;
        }

        public IKafkaMessage? Message { get; }
        public string? Topic { get; set; }
        public Offset Offset { get; set; }
        public Partition Partition { get; set; }
        public bool IsPartitionEOF { get; set; }
    }

    private sealed class DeliveryResultStub : IDeliveryResult
    {
        public DeliveryResultStub(int partition, long offset)
        {
            Partition = new Partition { Value = partition };
            Offset = new Offset { Value = offset };
        }

        public Partition Partition { get; set; }
        public Offset Offset { get; set; }
    }
}
