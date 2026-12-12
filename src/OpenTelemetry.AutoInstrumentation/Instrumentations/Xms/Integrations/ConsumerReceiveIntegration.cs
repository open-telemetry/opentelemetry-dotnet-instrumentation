// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Xms.Integrations;

/// <summary>
/// IBM XMS message consumer instrumentation: covers Receive() and ReceiveNoWait().
/// </summary>
[InstrumentMethod(
    assemblyName: IntegrationConstants.XmsAssemblyName,
    typeName: IntegrationConstants.MessageConsumerTypeName,
    methodName: IntegrationConstants.ReceiveMethodName,
    returnTypeName: IntegrationConstants.MessageInterfaceTypeName,
    parameterTypeNames: [],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
[InstrumentMethod(
    assemblyName: IntegrationConstants.XmsAssemblyName,
    typeName: IntegrationConstants.MessageConsumerTypeName,
    methodName: IntegrationConstants.ReceiveNoWaitMethodName,
    returnTypeName: IntegrationConstants.MessageInterfaceTypeName,
    parameterTypeNames: [],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
public static class ConsumerReceiveIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget>(TTarget instance)
    {
        return CallTargetState.GetDefault();
    }

    internal static CallTargetReturn<TResponse> OnMethodEnd<TTarget, TResponse>(TTarget instance, TResponse response, Exception? exception, in CallTargetState state)
    {
        XmsInstrumentation.TraceReceive(instance, response, exception);

        return new CallTargetReturn<TResponse>(response);
    }
}
