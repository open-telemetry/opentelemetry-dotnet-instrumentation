// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

// wraps IBM.WMQ.MQMessage
internal interface IMqMessage
{
    public byte[]? MessageId { get; }

    public byte[]? CorrelationId { get; }

    public void SetStringProperty(string name, string value);

    public string? GetStringProperty(string name);

    // GetStringProperty throws when the property does not exist, so the names are listed first.
    public IEnumerator GetPropertyNames(string name);
}
