// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Text;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms;
using OpenTelemetry.AutoInstrumentation.Util;
using OpenTelemetry.Context.Propagation;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq;

internal static class WmqInstrumentation
{
    private const string XmsAssemblyName = "amqmxmsstd";
    private const string MqExceptionTypeName = "IBM.WMQ.MQException";

    private static readonly char[] PaddingCharacters = [' ', '\0'];

    private static readonly ActivitySource Source = new("OpenTelemetry.AutoInstrumentation.Wmq", AutoInstrumentationVersion.Version);
    private static readonly Lazy<bool> ExperimentalSpanAttributesEnabled = new(() => Instrumentation.TracerSettings.Value.InstrumentationOptions.WmqExperimentalSpanAttributes);

    // The XMS client sends and receives through these classes, so they are skipped when XMS called them.
    // Keyed by the queue, topic or queue manager object: who uses an object does not change.
    private static readonly ConditionalWeakTable<object, object> CalledByXms = new();
    private static readonly object Yes = new();
    private static readonly object No = new();

    public static bool IsCalledByXms(object? instance)
    {
        if (instance is null)
        {
            return false;
        }

        try
        {
            if (CalledByXms.TryGetValue(instance, out var cached))
            {
                return ReferenceEquals(cached, Yes);
            }

            var calledByXms = FirstCallerAssembly() == XmsAssemblyName;
            CalledByXms.Add(instance, calledByXms ? Yes : No);
            return calledByXms;
        }
        catch
        {
            return false;
        }
    }

    public static Activity? StartProducerActivity(IMqMessage message, string? destination)
    {
        var name = destination is null
            ? MessagingAttributes.Values.SendOperationName
            : $"{MessagingAttributes.Values.SendOperationName} {destination}";

        var activity = Source.StartActivity(name, ActivityKind.Producer);
        if (activity is null)
        {
            return null;
        }

        if (activity.IsAllDataRequested)
        {
            SetCommonTags(activity, destination, MessagingAttributes.Values.SendOperationName);
        }

        try
        {
            Propagators.DefaultTextMapPropagator.Inject(
                new PropagationContext(activity.Context, Baggage.Current),
                message,
                WmqMessageSetter.Setter);
        }
        catch
        {
            // Instrumentation must never throw or break the customer application.
        }

        return activity;
    }

    /// <summary>
    /// The queue manager assigns the message id during the put, so it is read after the call returns.
    /// </summary>
    /// <param name="activity">The producer activity started before the put.</param>
    /// <param name="messageState">The duck typed message stashed in the call target state.</param>
    /// <param name="queueManager">The queue manager the message was put through.</param>
    /// <param name="exception">The exception thrown by the put, if any.</param>
    public static void EndProducerActivity(Activity activity, object? messageState, object? queueManager, Exception? exception)
    {
        if (activity.IsAllDataRequested)
        {
            if (messageState is IMqMessage message)
            {
                SetMessageIds(activity, message);
            }

            if (exception is null)
            {
                SetQueueManagerId(activity, queueManager);
            }
        }

        EndActivity(activity, exception);
    }

    public static void TraceReceive(object? destination, object? message, object? getOptions, Exception? exception, DateTimeOffset startTime)
    {
        if (IsNoMessageAvailable(exception))
        {
            return;
        }

        var destinationName = ResolveDestinationName(destination);
        var mqMessage = exception is null ? TryDuckCastOrNull<IMqMessage>(message) : null;

        var extracted = default(PropagationContext);
        if (mqMessage is not null)
        {
            try
            {
                extracted = Propagators.DefaultTextMapPropagator.Extract(default, mqMessage, WmqMessageGetter.GetValues);
            }
            catch
            {
                // Fall back to a default propagation context on any extraction failure.
            }

            if (extracted.Baggage.Count > 0)
            {
                Baggage.Current = extracted.Baggage;
            }
        }

        var operationName = MessagingAttributes.Values.ReceiveOperationName;
        var activity = Source.StartActivity(
            ActivityKind.Consumer,
            links: GetActivityLinks(extracted.ActivityContext),
            startTime: startTime,
            name: destinationName is null ? operationName : $"{operationName} {destinationName}");
        if (activity is null)
        {
            return;
        }

        if (activity.IsAllDataRequested)
        {
            SetCommonTags(activity, destinationName, operationName);

            if (mqMessage is not null)
            {
                SetMessageIds(activity, mqMessage);
            }

            if (IsBrowse(getOptions))
            {
                activity.SetTag(MessagingAttributes.Keys.IbmMq.Browse, true);
            }

            if (exception is null)
            {
                SetQueueManagerId(activity, QueueManagerOf(destination));
            }
        }

        EndActivity(activity, exception);
    }

    public static object? QueueManagerOf(object? destination)
    {
        return TryDuckCastOrNull<IMqDestination>(destination)?.ConnectionReference;
    }

    public static string? ResolveDestinationName(object? destination)
    {
        // MQQueue stores its name padded to 48 characters.
        var name = TryDuckCastOrNull<IMqDestination>(destination)?.Name?.Trim(PaddingCharacters);
        return string.IsNullOrEmpty(name) ? null : name;
    }

    /// <summary>
    /// Reads the queue manager identifier with an MQINQ and sets it when the experimental attributes are
    /// enabled. It is never cached: an automatic client reconnect can land on a different queue manager.
    /// </summary>
    /// <param name="activity">The span to enrich.</param>
    /// <param name="queueManager">The MQQueueManager the operation went through.</param>
    public static void SetQueueManagerId(Activity? activity, object? queueManager)
    {
        if (ExperimentalSpanAttributesEnabled.Value)
        {
            SetQueueManagerIdTag(activity, queueManager);
        }
    }

    public static void EndActivity(Activity activity, Exception? exception)
    {
        if (exception is not null)
        {
            activity.SetException(exception);

            // IBM.WMQ.MQException.Message is the reason code name, for example MQRC_Q_FULL.
            var errorType = exception.GetType().FullName == MqExceptionTypeName ? exception.Message : exception.GetType().FullName;
            activity.SetTag(GenericAttributes.Keys.ErrorType, errorType);
        }

        activity.Stop();
    }

    internal static void SetQueueManagerIdTag(Activity? activity, object? queueManager)
    {
        if (activity is not { IsAllDataRequested: true })
        {
            return;
        }

        try
        {
            var queueManagerId = TryDuckCastOrNull<IMqQueueManager>(queueManager)?.QueueManagerIdentifier?.Trim(PaddingCharacters);
            if (!string.IsNullOrEmpty(queueManagerId))
            {
                activity.SetTag(MessagingAttributes.Keys.IbmMq.QueueManagerId, queueManagerId);
            }
        }
        catch
        {
            // Instrumentation must never throw or break the customer application.
        }
    }

    // MQMD ids are 24 binary bytes. JMS and XMS report the same bytes as "ID:" and lower case hex, so a
    // message gets the same id whichever client sent or received it. An all zero id means unset.
    internal static string? FormatId(byte[]? id)
    {
        if (id is null || Array.TrueForAll(id, static b => b == 0))
        {
            return null;
        }

        var builder = new StringBuilder("ID:", 3 + (id.Length * 2));
        foreach (var b in id)
        {
            builder.Append(b.ToString("x2", CultureInfo.InvariantCulture));
        }

        return builder.ToString();
    }

    private static ActivityLink[] GetActivityLinks(ActivityContext activityContext)
    {
        return activityContext.IsValid() ? [new ActivityLink(activityContext)] : [];
    }

    private static void SetMessageIds(Activity activity, IMqMessage message)
    {
        try
        {
            var messageId = FormatId(message.MessageId);
            if (messageId is not null)
            {
                activity.SetTag(MessagingAttributes.Keys.MessageId, messageId);
            }

            var correlationId = FormatId(message.CorrelationId);
            if (correlationId is not null)
            {
                activity.SetTag(MessagingAttributes.Keys.ConversationId, correlationId);
            }
        }
        catch
        {
            // Instrumentation must never throw or break the customer application.
        }
    }

    private static void SetCommonTags(Activity activity, string? destination, string operationName)
    {
        activity.SetTag(MessagingAttributes.Keys.MessagingSystemName, MessagingAttributes.Values.IbmMqMessagingSystemName);
        activity.SetTag(MessagingAttributes.Keys.MessagingOperationName, operationName);
        activity.SetTag(MessagingAttributes.Keys.MessagingOperationType, operationName);

        if (destination is not null)
        {
            activity.SetTag(MessagingAttributes.Keys.DestinationName, destination);
        }
    }

    private static bool IsNoMessageAvailable(Exception? exception)
    {
        return exception is not null &&
               exception.GetType().FullName == MqExceptionTypeName &&
               exception.Message == "MQRC_NO_MSG_AVAILABLE";
    }

    private static bool IsBrowse(object? getOptions)
    {
        return TryDuckCastOrNull<IMqGetMessageOptions>(getOptions) is { } options &&
               (options.Options & IntegrationConstants.BrowseOptionsMask) != 0;
    }

    private static T? TryDuckCastOrNull<T>(object? candidate)
        where T : class
    {
        if (candidate is null)
        {
            return null;
        }

        try
        {
            return candidate.TryDuckCast<T>(out var value) ? value : null;
        }
        catch
        {
            return null;
        }
    }

    // The assembly of the first frame above the MQ classes and the instrumentation.
    private static string? FirstCallerAssembly()
    {
        foreach (var frame in new StackTrace(fNeedFileInfo: false).GetFrames())
        {
            var assemblyName = frame.GetMethod()?.DeclaringType?.Assembly.GetName().Name;
            if (assemblyName is null ||
                assemblyName == IntegrationConstants.WmqAssemblyName ||
                assemblyName.StartsWith("OpenTelemetry.AutoInstrumentation", StringComparison.Ordinal) ||
                assemblyName.StartsWith("System.", StringComparison.Ordinal) ||
                assemblyName == "mscorlib")
            {
                continue;
            }

            return assemblyName;
        }

        return null;
    }
}
