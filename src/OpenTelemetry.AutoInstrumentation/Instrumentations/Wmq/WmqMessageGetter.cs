// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.Xms;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations.Wmq;

internal static class WmqMessageGetter
{
    public static IEnumerable<string>? GetValues(IMqMessage carrier, string key)
    {
        try
        {
            var name = XmsMessagePropertyNames.Sanitize(key);

            // GetStringProperty throws MQRC_PROPERTY_NOT_AVAILABLE for a missing property, which is the usual case.
            if (!carrier.GetPropertyNames(name).MoveNext())
            {
                return null;
            }

            var value = carrier.GetStringProperty(name);

            return value is null ? null : new[] { value };
        }
        catch
        {
            return null;
        }
    }
}
