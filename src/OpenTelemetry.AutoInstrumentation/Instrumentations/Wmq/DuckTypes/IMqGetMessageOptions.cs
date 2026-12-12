// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;

// wraps IBM.WMQ.MQGetMessageOptions
internal interface IMqGetMessageOptions
{
    public int Options { get; }
}
