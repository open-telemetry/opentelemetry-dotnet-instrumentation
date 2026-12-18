// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.CallTarget;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Xms.Integrations;

/// <summary>
/// IBM XMS message consumer instrumentation: covers Receive(long).
/// </summary>
[InstrumentMethod(
    assemblyName: IntegrationConstants.XmsAssemblyName,
    typeName: IntegrationConstants.MessageConsumerTypeName,
    methodName: IntegrationConstants.ReceiveMethodName,
    returnTypeName: IntegrationConstants.MessageInterfaceTypeName,
    parameterTypeNames: [ClrNames.Int64],
    minimumVersion: IntegrationConstants.MinVersion,
    maximumVersion: IntegrationConstants.MaxVersion,
    integrationName: IntegrationConstants.IntegrationName,
    type: InstrumentationType.Trace)]
public static class ConsumerReceiveTimeoutIntegration
{
    internal static CallTargetState OnMethodBegin<TTarget>(TTarget instance, long timeout)
    {
        return CallTargetState.GetDefault();
    }

    internal static CallTargetReturn<TResponse> OnMethodEnd<TTarget, TResponse>(TTarget instance, TResponse response, Exception? exception, in CallTargetState state)
    {
        XmsInstrumentation.TraceReceive(instance, response, exception);

        return new CallTargetReturn<TResponse>(response);
    }
}
