// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Configurations;
using OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration;
using OpenTelemetry.Metrics;
using YamlParser = OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration.Parser.Parser;

namespace OpenTelemetry.AutoInstrumentation.Tests.Configurations.FileBased;

public class FilebasedMetricsSettingsTests
{
    [Fact]
    public void LoadFile_SetsPeriodicReadersCorrectly()
    {
        var readerConfig = new MetricReaderConfig
        {
            Periodic = new PeriodicMetricReaderConfig
            {
                Interval = 1000,
                Timeout = 2000,
                Exporter = new MetricPeriodicExporterConfig
                {
                    OtlpHttp = new OtlpHttpExporterConfig
                    {
                        Endpoint = "http://localhost:4318/v1/metrics"
                    }
                }
            }
        };

        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                Readers = [readerConfig]
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.True(settings.MetricsEnabled);
        Assert.Empty(settings.MetricExporters);
        Assert.NotNull(settings.Readers);
        var readers = Assert.Single(settings.Readers);
        Assert.NotNull(readers.Periodic);
        Assert.NotNull(readers.Periodic!.Exporter);
        Assert.NotNull(readers.Periodic!.Exporter!.OtlpHttp);
    }

    [Fact]
    public void LoadFile_SetsPullReadersCorrectly()
    {
        var readerConfig = new MetricReaderConfig
        {
            Pull = new PullMetricReaderConfig
            {
                Exporter = new MetricPullExporterConfig
                {
                    Prometheus = new object()
                }
            }
        };

        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                Readers = [readerConfig]
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.True(settings.MetricsEnabled);
        Assert.Empty(settings.MetricExporters);
        Assert.NotNull(settings.Readers);
        var readers = Assert.Single(settings.Readers);
        Assert.NotNull(readers.Pull);
        Assert.NotNull(readers.Pull!.Exporter);
        Assert.NotNull(readers.Pull!.Exporter!.Prometheus);
    }

    [Fact]
    public void LoadFile_DisablesMetrics_WhenNoReadersConfigured()
    {
        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                Readers = []
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.False(settings.MetricsEnabled);
        Assert.Empty(settings.MetricExporters);
        Assert.NotNull(settings.Readers);
        Assert.Empty(settings.Readers!);
    }

    [Fact]
    public void LoadFile_HandlesNullExporterGracefully()
    {
        var readerConfig = new MetricReaderConfig
        {
            Periodic = new PeriodicMetricReaderConfig
            {
                Exporter = null
            }
        };

        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                Readers = [readerConfig]
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.True(settings.MetricsEnabled);
        Assert.Empty(settings.MetricExporters);
        Assert.NotNull(settings.Readers);
    }

    [Theory]
    [InlineData("fail_fast: true\nmeter_provider:\n  readers: []\n")]
    [InlineData("fail_fast: true\n")]
    public void LoadFile_ExemplarFilterDefaultsToTraceBased_WhenOmitted(string yaml)
    {
        var configuration = YamlParser.ParseYamlContent<YamlConfiguration>(yaml);

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.Equal(ExemplarFilterType.TraceBased, settings.ExemplarFilter);
    }

    [Theory]
    [InlineData("always_on", ExemplarFilterType.AlwaysOn)]
    [InlineData("always_off", ExemplarFilterType.AlwaysOff)]
    [InlineData("trace_based", ExemplarFilterType.TraceBased)]
    public void LoadFile_SetsExemplarFilter(string exemplarFilter, ExemplarFilterType expected)
    {
        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                ExemplarFilter = exemplarFilter
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.Equal(expected, settings.ExemplarFilter);
    }

    [Theory]
    [InlineData("null")]
    [InlineData("~")]
    [InlineData("")]
    [InlineData("${OTEL_DOTNET_AUTO_TESTS_UNSET_EXEMPLAR_FILTER}")]
    public void LoadFile_ExemplarFilterDefaultsToTraceBased_WhenYamlValueIsNull(string yamlValue)
    {
        // fail_fast makes the test fail if a YAML null is treated as an unsupported value.
        var configuration = YamlParser.ParseYamlContent<YamlConfiguration>(
            $"fail_fast: true\nmeter_provider:\n  exemplar_filter: {yamlValue}\n");

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.Equal(ExemplarFilterType.TraceBased, settings.ExemplarFilter);
    }

    [Theory]
    [InlineData("unsupported")]
    [InlineData("ALWAYS_ON")]
    public void LoadFile_ExemplarFilterFallsBackToTraceBased_WhenValueIsNotSupported(string exemplarFilter)
    {
        var configuration = new YamlConfiguration
        {
            MeterProvider = new MeterProviderConfiguration
            {
                ExemplarFilter = exemplarFilter
            }
        };

        var settings = new MetricSettings();

        settings.LoadFile(configuration);

        Assert.Equal(ExemplarFilterType.TraceBased, settings.ExemplarFilter);
    }

    [Fact]
    public void LoadFile_ExemplarFilterThrows_WhenValueIsNotSupportedAndFailFastIsEnabled()
    {
        var configuration = new YamlConfiguration
        {
            FailFast = true,
            MeterProvider = new MeterProviderConfiguration
            {
                ExemplarFilter = "unsupported"
            }
        };

        var settings = new MetricSettings();

        Assert.Throws<NotSupportedException>(() => settings.LoadFile(configuration));
    }
}
