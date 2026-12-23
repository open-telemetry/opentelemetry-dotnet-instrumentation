// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

namespace OpenTelemetry.AutoInstrumentation.Configurations;

/// <summary>
/// Which set of semantic conventions an instrumentation emits.
/// </summary>
internal enum SemanticConventionMode
{
    /// <summary>
    /// Keep emitting the experimental conventions the instrumentation emitted
    /// previously. This is the default until the conventions are stable.
    /// </summary>
    Old,

    /// <summary>
    /// Emit the stable conventions and stop emitting the old ones.
    /// </summary>
    Stable,

    /// <summary>
    /// Emit both sets, so telemetry consumers can migrate without a gap.
    /// </summary>
    Both
}

/// <summary>
/// Reads <c>OTEL_SEMCONV_STABILITY_OPT_IN</c>, a comma-separated list of
/// category-specific values such as <c>messaging</c> or <c>messaging/dup</c>.
/// </summary>
internal sealed class SemanticConventionOptIn
{
    private const string MessagingCategory = "messaging";
    private const string MessagingDupCategory = "messaging/dup";

    private SemanticConventionOptIn(SemanticConventionMode messaging)
    {
        Messaging = messaging;
    }

    /// <summary>
    /// Gets the conventions the messaging instrumentations should emit.
    /// </summary>
    public SemanticConventionMode Messaging { get; }

    /// <summary>
    /// Parses the opt-in list. Unknown categories are ignored, so a value aimed
    /// at another signal does not change messaging behavior.
    /// </summary>
    /// <param name="value">The raw configuration value, possibly null.</param>
    /// <returns>The parsed opt-in.</returns>
    public static SemanticConventionOptIn Parse(string? value)
    {
        return new SemanticConventionOptIn(ParseCategory(value, MessagingCategory, MessagingDupCategory));
    }

    private static SemanticConventionMode ParseCategory(string? value, string stable, string dup)
    {
        if (string.IsNullOrWhiteSpace(value))
        {
            return SemanticConventionMode.Old;
        }

        var mode = SemanticConventionMode.Old;

        foreach (var entry in value!.Split(','))
        {
            var category = entry.Trim();

            // "/dup" wins over "stable" whenever both are listed, whatever the order.
            if (category.Equals(dup, StringComparison.OrdinalIgnoreCase))
            {
                return SemanticConventionMode.Both;
            }

            if (category.Equals(stable, StringComparison.OrdinalIgnoreCase))
            {
                mode = SemanticConventionMode.Stable;
            }
        }

        return mode;
    }
}
