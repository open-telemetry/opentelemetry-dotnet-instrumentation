// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq;

internal static class WmqMessageSetter
{
    public static readonly Action<IMqMessage, string, string> Setter = SetProperty;

    private static void SetProperty(IMqMessage carrier, string key, string value)
    {
        try
        {
            // Message property names are restricted like the XMS ones, so a context written here is read back by XMS.
            carrier.SetStringProperty(XmsMessagePropertyNames.Sanitize(key), value);
        }
        catch
        {
            // Instrumentation must never throw or break the customer application.
        }
    }
}
