// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.DuckTyping;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.Integrations;

/// <summary>
/// IBM MQ classes for .NET MQDestination.Put(MQMessage, MQPutMessageOptions) instrumentation.
/// The other MQQueue and MQTopic Put overloads call this one.
/// </summary>
[InstrumentMethod(
    assemblyName: IntegrationConstants.WmqAssemblyName,
    typeName: IntegrationConstants.DestinationTypeName,
    methodName: IntegrationConstants.PutMethodName,
    returnTypeName: ClrNames.Void,
    parameterTypeNames: [IntegrationConstants.MessageTypeName, IntegrationConstants.PutMessageOptionsTypeName],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
public static class DestinationPutIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget, TMessage, TOptions>(TTarget instance, TMessage message, TOptions options)
        where TMessage : IMqMessage, IDuckType
    {
        if (message.Instance is null || WmqInstrumentation.IsCalledByXms(instance))
        {
            return CallTargetState.GetDefault();
        }

        var destination = WmqInstrumentation.ResolveDestinationName(instance);
        return new CallTargetState(WmqInstrumentation.StartProducerActivity(message, destination), message);
    }

    internal static CallTargetReturn OnMethodEnd<TTarget>(TTarget instance, Exception? exception, in CallTargetState state)
    {
        if (state.Activity is null)
        {
            return CallTargetReturn.GetDefault();
        }

        WmqInstrumentation.EndProducerActivity(state.Activity, state.State, WmqInstrumentation.QueueManagerOf(instance), exception);

        return CallTargetReturn.GetDefault();
    }
}
