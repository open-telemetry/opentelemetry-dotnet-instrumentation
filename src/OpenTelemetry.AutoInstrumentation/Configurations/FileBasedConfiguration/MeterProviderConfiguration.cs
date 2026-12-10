// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using Vendors.YamlDotNet.Serialization;

namespace OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration;

internal class MeterProviderConfiguration
{
    [YamlMember(Alias = "readers")]
    public List<MetricReaderConfig> Readers { get; set; } = [];

    /// <summary>
    /// Gets or sets the exemplar filter.
    /// Values include: always_on, always_off, trace_based.
    /// If omitted or null, trace_based is used.
    /// </summary>
    [YamlMember(Alias = "exemplar_filter")]
    public string ExemplarFilter { get; set; } = "trace_based";
}
