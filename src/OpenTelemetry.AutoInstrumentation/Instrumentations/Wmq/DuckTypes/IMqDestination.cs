// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.DuckTyping;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

// wraps IBM.WMQ.MQDestination (MQQueue and MQTopic).
// The public Name property issues an MQINQ when the name is not known yet, which fails unless the
// object was opened for inquiry, so the protected field it caches in is read instead. MQQueue
// stores the name padded to 48 characters; MQTopic never stores one.
internal interface IMqDestination
{
    [DuckField(Name = "name")]
    public string? Name { get; }

    public object? ConnectionReference { get; }
}
