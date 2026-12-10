// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.Integrations;

/// <summary>
/// IBM MQ classes for .NET MQDestination.Get(MQMessage, MQGetMessageOptions, int) instrumentation.
/// The other MQQueue and MQTopic Get overloads call this one.
/// </summary>
[InstrumentMethod(
    assemblyName: IntegrationConstants.WmqAssemblyName,
    typeName: IntegrationConstants.DestinationTypeName,
    methodName: IntegrationConstants.GetMethodName,
    returnTypeName: ClrNames.Void,
    parameterTypeNames: [IntegrationConstants.MessageTypeName, IntegrationConstants.GetMessageOptionsTypeName, ClrNames.Int32],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
public static class DestinationGetIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget, TMessage, TOptions>(TTarget instance, TMessage message, TOptions options, int maxMessageSize)
    {
        if (message is null || WmqInstrumentation.IsCalledByXms(instance))
        {
            return CallTargetState.GetDefault();
        }

        // The message is an out parameter in all but name, so the span is created after the call. It starts
        // here to include the time spent waiting for a message.
        return new CallTargetState(null, new GetArguments(message, options), DateTimeOffset.UtcNow);
    }

    internal static CallTargetReturn OnMethodEnd<TTarget>(TTarget instance, Exception? exception, in CallTargetState state)
    {
        if (state.State is GetArguments arguments)
        {
            WmqInstrumentation.TraceReceive(instance, arguments.Message, arguments.Options, exception, state.StartTime ?? DateTimeOffset.UtcNow);
        }

        return CallTargetReturn.GetDefault();
    }

    // A class, not a record: net462 has no IsExternalInit.
    private sealed class GetArguments(object? message, object? options)
    {
        public object? Message { get; } = message;

        public object? Options { get; } = options;
    }
}
