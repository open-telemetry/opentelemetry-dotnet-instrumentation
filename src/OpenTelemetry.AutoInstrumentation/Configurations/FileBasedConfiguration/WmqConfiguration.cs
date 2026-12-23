// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration.Parser;
using Vendors.YamlDotNet.Serialization;

namespace OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration;

[EmptyObjectOnEmptyYaml]
internal class WmqConfiguration
{
    /// <summary>
    /// Gets or sets a value indicating whether the IBM MQ (IBM MQ classes for .NET) instrumentation sets experimental span attributes,
    /// including ibm.mq.queue_manager.id.
    /// </summary>
    [YamlMember(Alias = "experimental_span_attributes")]
    public bool ExperimentalSpanAttributes { get; set; }
}
