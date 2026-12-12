// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration;
using OpenTelemetry.AutoInstrumentation.Configurations.Otlp;

namespace OpenTelemetry.AutoInstrumentation.Tests.Configurations.FileBased;

public class FilebasedOtlpSettingsTests
{
    [Fact]
    public void HeadersList_ValueContainingEqualsSign_IsPreserved()
    {
        // '=' is a valid W3C Baggage value character, e.g. in base64 padded credentials.
        var config = new OtlpHttpExporterConfig { HeadersList = "Authorization=Basic dXNlcjpwYXNzd29yZA==" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("Authorization=Basic dXNlcjpwYXNzd29yZA==", settings.Headers);
    }

    [Fact]
    public void HeadersList_WhitespaceAroundSeparators_IsTrimmed()
    {
        var config = new OtlpHttpExporterConfig { HeadersList = "api-key = 1234, x-tenant=acme" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("api-key=1234,x-tenant=acme", settings.Headers);
    }

    [Fact]
    public void HeadersList_EntryWithoutSeparator_IsSkipped()
    {
        var config = new OtlpHttpExporterConfig { HeadersList = "api-key,x-tenant=acme" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("x-tenant=acme", settings.Headers);
    }

    [Fact]
    public void HeadersList_EmptyValue_IsPreserved()
    {
        // A W3C Baggage value is a sequence of zero or more characters.
        var config = new OtlpHttpExporterConfig { HeadersList = "x-review= " };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("x-review=", settings.Headers);
    }

    [Fact]
    public void HeadersList_EntryWithoutName_IsSkipped()
    {
        var config = new OtlpHttpExporterConfig { HeadersList = " =orphan,x-tenant=acme" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("x-tenant=acme", settings.Headers);
    }

    [Fact]
    public void HeadersList_PercentEncodedName_IsPassedOnEncoded()
    {
        // The SDK percent-decodes the names itself, so the encoding has to survive.
        var config = new OtlpHttpExporterConfig { HeadersList = "%61uthorization=token" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("%61uthorization=token", settings.Headers);
    }

    [Fact]
    public void HeadersList_InvalidPercentEscapeInName_IsPassedOn()
    {
        var config = new OtlpHttpExporterConfig { HeadersList = "x-%zz=1" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("x-%zz=1", settings.Headers);
    }

    [Fact]
    public void Headers_TakePrecedenceOverHeadersList_ForAPercentEncodedName()
    {
        // '%61uthorization' and 'Authorization' are the same header once decoded, and sending
        // both to the SDK stops the request.
        var config = new OtlpHttpExporterConfig
        {
            HeadersList = "%61uthorization=fromHeadersList",
            Headers = [new Header { Name = "Authorization", Value = "fromHeaders" }]
        };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("Authorization=fromHeaders", settings.Headers);
    }

    [Fact]
    public void HeadersList_SameNameEncodedDifferently_KeepsTheLastEntry()
    {
        var config = new OtlpHttpExporterConfig { HeadersList = "%61uthorization=first,Authorization=second" };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("Authorization=second", settings.Headers);
    }

    [Fact]
    public void Headers_TakePrecedenceOverHeadersList_ForTheSameKey()
    {
        var config = new OtlpHttpExporterConfig
        {
            HeadersList = " api-key=fromHeadersList",
            Headers = [new Header { Name = "api-key", Value = "fromHeaders" }]
        };

        var settings = new OtlpSettings(OtlpSignalType.Traces, config);

        Assert.Equal("api-key=fromHeaders", settings.Headers);
    }
}
