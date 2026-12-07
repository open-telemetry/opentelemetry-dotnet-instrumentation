// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Net;
using Google.Protobuf;

#if NET
using Microsoft.AspNetCore.Http;
#endif

namespace IntegrationTests.Helpers;

internal static class CollectorResponseHelper
{
#if NETFRAMEWORK
    public static void GenerateEmptyProtobufResponse<T>(this HttpListenerContext ctx)
        where T : IMessage, new()
    {
        // NOTE: HttpStreamRequest doesn't support Transfer-Encoding: Chunked
        // (Setting content-length avoids that)
        ctx.Response.ContentType = "application/x-protobuf";
        ctx.Response.StatusCode = (int)HttpStatusCode.OK;
        var responseMessage = new T();
        ctx.Response.ContentLength64 = responseMessage.CalculateSize();
        responseMessage.WriteTo(ctx.Response.OutputStream);
        ctx.Response.Close();
    }

#endif

#if NET
    public static async Task GenerateEmptyProtobufResponseAsync<T>(this HttpContext ctx)
        where T : IMessage, new()
    {
        ctx.Response.ContentType = "application/x-protobuf";
        ctx.Response.StatusCode = (int)HttpStatusCode.OK;
        var responseMessage = new T();
        ctx.Response.ContentLength = responseMessage.CalculateSize();

        using var outMemory = new MemoryStream();
        responseMessage.WriteTo(outMemory);

        await ctx.Response.Body.WriteAsync(outMemory.GetBuffer().AsMemory(0, (int)outMemory.Length)).ConfigureAwait(false);
        await ctx.Response.CompleteAsync().ConfigureAwait(false);
    }

#endif
}
