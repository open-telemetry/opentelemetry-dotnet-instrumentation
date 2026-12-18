// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;

namespace OpenTelemetry.AutoInstrumentation.Build;

internal static class AssemblyManifestReader
{
    public static (string Name, Version Version)? ReadIdentity(string path)
    {
        using var stream = File.OpenRead(path);
        using var peReader = new PEReader(stream);
        if (!peReader.HasMetadata)
        {
            return null;
        }

        var metadata = peReader.GetMetadataReader(MetadataReaderOptions.None);
        if (!metadata.IsAssembly)
        {
            return null;
        }

        var assembly = metadata.GetAssemblyDefinition();
        return (metadata.GetString(assembly.Name), assembly.Version);
    }
}
