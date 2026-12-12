// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

// wraps IBM.WMQ.MQQueueManager
internal interface IMqQueueManager
{
    // MQCA_Q_MGR_IDENTIFIER. Unlike the XMS connection properties this is an MQINQ on every read.
    public string? QueueManagerIdentifier { get; }
}
