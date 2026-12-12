// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq;

internal static class IntegrationConstants
{
    public const string IntegrationName = "Wmq";
    public const string WmqAssemblyName = "amqmdnetstd";
    public const string DestinationTypeName = "IBM.WMQ.MQDestination";
    public const string QueueManagerTypeName = "IBM.WMQ.MQQueueManager";
    public const string MessageTypeName = "IBM.WMQ.MQMessage";
    public const string PutMessageOptionsTypeName = "IBM.WMQ.MQPutMessageOptions";
    public const string GetMessageOptionsTypeName = "IBM.WMQ.MQGetMessageOptions";
    public const string PutMethodName = "Put";
    public const string GetMethodName = "Get";
    public const string MinVersion = "9.0.0";
    public const string MaxVersion = "10.65535.65535";

    // MQOT_TOPIC. MQQueueManager.Put takes the object type as its first argument.
    public const int TopicObjectType = 8;

    // MQRC_NO_MSG_AVAILABLE. A Get that times out throws this, which is not an error.
    public const int NoMessageAvailableReason = 2033;

    // MQGMO_BROWSE_FIRST | MQGMO_BROWSE_NEXT | MQGMO_BROWSE_MSG_UNDER_CURSOR.
    public const int BrowseOptionsMask = 0x10 | 0x20 | 0x800;
}
