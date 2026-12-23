// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#if NET11_0
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using OpenTelemetry.AutoInstrumentation.Build;

namespace OpenTelemetry.AutoInstrumentation.BuildTasks.Tests;

public class AssemblyManifestReaderTests
{
    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void ReadsIdentityWhenModuleHasAnAssemblyManifest(bool hasAssemblyManifest)
    {
        var temporaryDirectory = Directory.CreateTempSubdirectory();
        try
        {
            var path = Path.Combine(temporaryDirectory.FullName, "renamed.dll");
            WriteModule(path, hasAssemblyManifest);

            var identity = AssemblyManifestReader.ReadIdentity(path);

            if (hasAssemblyManifest)
            {
                Assert.Equal(("RedirectedAssembly", new Version(1, 2, 3, 4)), identity);
            }
            else
            {
                Assert.Null(identity);
            }
        }
        finally
        {
            temporaryDirectory.Delete(recursive: true);
        }
    }

    private static void WriteModule(string path, bool hasAssemblyManifest)
    {
        var metadata = new MetadataBuilder();
        metadata.AddModule(0, metadata.GetOrAddString("RedirectedAssembly.dll"), metadata.GetOrAddGuid(Guid.NewGuid()), default, default);
        if (hasAssemblyManifest)
        {
            // The build only needs the manifest name and version, even if the culture is invalid.
            metadata.AddAssembly(metadata.GetOrAddString("RedirectedAssembly"), new Version(1, 2, 3, 4), metadata.GetOrAddString("!"), default, default, default);
        }

        var peBuilder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata), new BlobBuilder());
        var image = new BlobBuilder();
        peBuilder.Serialize(image);

        using var stream = File.Create(path);
        image.WriteContentTo(stream);
    }
}
#endif
