// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Globalization;

namespace OpenTelemetry.AutoInstrumentation.Instrumentations;

internal static class LogExceptionAttributes
{
    private const string TypeKey = "exception.type";
    private const string MessageKey = "exception.message";
    private const string StackTraceKey = "exception.stacktrace";

    public static IEnumerable<KeyValuePair<string, object?>>? ApplyPropertyPrecedence(ref Exception? exception, IEnumerable<KeyValuePair<string, object?>>? properties)
    {
        if (exception is null || properties is null)
        {
            return properties;
        }

        // A bridge that already builds a new list per event hands it over, so it is extended in place instead of copied.
        var merged = properties as List<KeyValuePair<string, object?>> ?? properties.ToList();
        if (!merged.Exists(property => property.Key is TypeKey or MessageKey or StackTraceKey))
        {
            return merged;
        }

        AddIfMissing(merged, TypeKey, exception, static e => e.GetType().Name);
        AddIfMissing(merged, MessageKey, exception, static e => e.Message);
        AddIfMissing(merged, StackTraceKey, exception, ToInvariantString);

        // Passing the exception on would make RecordException append a second copy of all three keys.
        exception = null;
        return merged;
    }

    private static void AddIfMissing(List<KeyValuePair<string, object?>> properties, string key, Exception exception, Func<Exception, string> getValue)
    {
        if (!properties.Exists(property => property.Key == key))
        {
            properties.Add(new KeyValuePair<string, object?>(key, getValue(exception)));
        }
    }

    private static string ToInvariantString(Exception exception)
    {
        var originalUICulture = Thread.CurrentThread.CurrentUICulture;
        try
        {
            Thread.CurrentThread.CurrentUICulture = CultureInfo.InvariantCulture;
            return exception.ToString();
        }
        finally
        {
            Thread.CurrentThread.CurrentUICulture = originalUICulture;
        }
    }
}
