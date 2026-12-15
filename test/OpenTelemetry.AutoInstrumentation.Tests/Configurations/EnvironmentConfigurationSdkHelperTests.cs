// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using OpenTelemetry.AutoInstrumentation.Configurations;
using OpenTelemetry.AutoInstrumentation.Tests.Util;
using OpenTelemetry.Context.Propagation;

namespace OpenTelemetry.AutoInstrumentation.Tests.Configurations;

public class EnvironmentConfigurationSdkHelperTests
{
    private static readonly PropagationContext Context = new(
        new ActivityContext(ActivityTraceId.CreateRandom(), ActivitySpanId.CreateRandom(), ActivityTraceFlags.Recorded, traceState: null, isRemote: true),
        Baggage.Create(new Dictionary<string, string> { { "key", "value" } }));

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    public void UseEnvironmentVariables_PropagatorsNotSpecified_KeepsSdkDefaultPropagator(string? propagators)
    {
        var propagator = UseEnvironmentVariables(propagators);

        Assert.Same(Propagators.DefaultTextMapPropagator, propagator);
    }

    [Fact]
    public void UseEnvironmentVariables_NonePropagator_ConfiguresNoOpPropagator()
    {
        var propagator = UseEnvironmentVariables("none");

        var carrier = new Dictionary<string, string>
        {
            { "traceparent", "00-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-01" }
        };

        propagator.Inject(Context, carrier, (target, key, value) => target[key] = value);

        Assert.Equal(["traceparent"], carrier.Keys);
        Assert.Equal(default, propagator.Extract(default, carrier, (source, key) => source.TryGetValue(key, out var value) ? [value] : []));
    }

    [Fact]
    public void UseEnvironmentVariables_NonePropagatorWithOtherPropagator_ConfiguresOtherPropagator()
    {
        var propagator = UseEnvironmentVariables("baggage,none");

        var carrier = new Dictionary<string, string>();

        propagator.Inject(Context, carrier, (target, key, value) => target[key] = value);

        Assert.Equal(["baggage"], carrier.Keys);
    }

    private static TextMapPropagator UseEnvironmentVariables(string? propagators)
    {
        using var envScope = new EnvironmentScope(new Dictionary<string, string?>()
        {
            { ConfigurationKeys.Sdk.Propagators, propagators }
        });

        var originalPropagator = Propagators.DefaultTextMapPropagator;

        try
        {
            EnvironmentConfigurationSdkHelper.UseEnvironmentVariables(Settings.FromDefaultSources<SdkSettings>(false));

            return Propagators.DefaultTextMapPropagator;
        }
        finally
        {
            Sdk.SetDefaultTextMapPropagator(originalPropagator);
        }
    }
}
