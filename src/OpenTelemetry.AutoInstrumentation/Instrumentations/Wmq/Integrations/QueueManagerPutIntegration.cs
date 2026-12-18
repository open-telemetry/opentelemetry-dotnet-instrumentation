// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.Integrations;

/// <summary>
/// IBM MQ classes for .NET MQQueueManager.Put(int, string, string, string, MQMessage, MQPutMessageOptions, string)
/// instrumentation, an MQPUT1 that does not open the queue. The other MQQueueManager.Put overloads call this one.
/// </summary>
[InstrumentMethod(
    assemblyName: IntegrationConstants.WmqAssemblyName,
    typeName: IntegrationConstants.QueueManagerTypeName,
    methodName: IntegrationConstants.PutMethodName,
    returnTypeName: ClrNames.Void,
    parameterTypeNames: [ClrNames.Int32, ClrNames.String, ClrNames.String, ClrNames.String, IntegrationConstants.MessageTypeName, IntegrationConstants.PutMessageOptionsTypeName, ClrNames.String],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
public static class QueueManagerPutIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget, TMessage, TOptions>(TTarget instance, int type, string? destinationName, string? queueManagerName, string? topicString, TMessage message, TOptions options, string? alternateUserId)
        where TMessage : IMqMessage, IDuckType
    {
        if (message.Instance is null || WmqInstrumentation.IsCalledByXms(instance))
        {
            return CallTargetState.GetDefault();
        }

        var destination = type == IntegrationConstants.TopicObjectType ? topicString : destinationName;
        return new CallTargetState(WmqInstrumentation.StartProducerActivity(message, string.IsNullOrEmpty(destination) ? null : destination), message);
    }

    internal static CallTargetReturn OnMethodEnd<TTarget>(TTarget instance, Exception? exception, in CallTargetState state)
    {
        if (state.Activity is null)
        {
            return CallTargetReturn.GetDefault();
        }

        WmqInstrumentation.EndProducerActivity(state.Activity, state.State, instance, exception);

        return CallTargetReturn.GetDefault();
    }
}
