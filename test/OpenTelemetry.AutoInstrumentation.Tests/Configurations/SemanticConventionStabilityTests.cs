// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Configurations;

namespace OpenTelemetry.AutoInstrumentation.Tests.Configurations;

public class SemanticConventionStabilityTests
{
    [Fact]
    public void UnsetOptInKeepsTheOldConventions()
    {
        var opt_in = SemanticConventionOptIn.Parse(null);

        Assert.Equal(SemanticConventionMode.Old, opt_in.Messaging);
    }

    [Theory]
    [InlineData("")]
    [InlineData("   ")]
    [InlineData("http,database")]
    [InlineData("not-a-category")]
    public void UnrelatedOrEmptyValuesKeepTheOldConventions(string value)
    {
        var opt_in = SemanticConventionOptIn.Parse(value);

        Assert.Equal(SemanticConventionMode.Old, opt_in.Messaging);
    }

    [Theory]
    [InlineData("messaging")]
    [InlineData("http,messaging")]
    [InlineData(" messaging , http ")]
    [InlineData("MESSAGING")]
    public void MessagingSelectsTheStableConventions(string value)
    {
        var opt_in = SemanticConventionOptIn.Parse(value);

        Assert.Equal(SemanticConventionMode.Stable, opt_in.Messaging);
    }

    [Theory]
    [InlineData("messaging/dup")]
    [InlineData("http,messaging/dup")]
    [InlineData("MESSAGING/DUP")]
    public void MessagingDupEmitsBothSets(string value)
    {
        var opt_in = SemanticConventionOptIn.Parse(value);

        Assert.Equal(SemanticConventionMode.Both, opt_in.Messaging);
    }

    [Theory]
    [InlineData("messaging,messaging/dup")]
    [InlineData("messaging/dup,messaging")]
    public void DupTakesPrecedenceOverStable(string value)
    {
        // The spec is explicit: messaging/dup wins when both are present,
        // regardless of order.
        var opt_in = SemanticConventionOptIn.Parse(value);

        Assert.Equal(SemanticConventionMode.Both, opt_in.Messaging);
    }

    [Fact]
    public void SettingsReadTheEnvironmentVariableKey()
    {
        Assert.Equal(
            "OTEL_SEMCONV_STABILITY_OPT_IN",
            ConfigurationKeys.SemanticConventionStabilityOptIn);
    }
}
