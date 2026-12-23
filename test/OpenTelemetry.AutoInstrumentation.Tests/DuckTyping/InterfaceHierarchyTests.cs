// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.DuckTyping;

namespace OpenTelemetry.AutoInstrumentation.Tests.DuckTyping;

/// <summary>
/// Call target integrations duck type against the declared (interface) type of an argument, not
/// against its runtime class, so the target type is often an interface whose methods are partly
/// declared on base interfaces.
/// </summary>
public class InterfaceHierarchyTests
{
    private interface IBaseTarget
    {
        string? Get(string key);

        void Set(string key, string value);

        bool Has(string key);

        void Put(object key, string value);
    }

    private interface IDerivedTarget : IBaseTarget
    {
        string Describe();
    }

    private interface IGrandchildTarget : IDerivedTarget
    {
    }

    private interface IReader
    {
        string? Get(string key);
    }

    private interface IReaderWriter : IReader
    {
        void Set(string key, string value);

        string Describe();
    }

    private interface IReaderWriterChild : IReader
    {
        bool Has(string key);
    }

    private interface IKeyWriter
    {
        void Put(IKey key, string value);
    }

    private interface IKey
    {
        string Value { get; }
    }

    private interface IDescriber
    {
        string Describe();
    }

    private interface IClassMethod
    {
        string NotVirtual(IKey key);
    }

    private interface IMissingMethod
    {
        void DoesNotExist();
    }

    [Fact]
    public void ProxyBindsToMethodDeclaredOnBaseInterface()
    {
        var proxy = CreateProxy<IReader, IDerivedTarget>(new Target { Values = { ["key"] = "value" } });

        Assert.Equal("value", proxy.Get("key"));
    }

    [Fact]
    public void ProxyBindsToMethodDeclaredOnDistantBaseInterface()
    {
        var proxy = CreateProxy<IReader, IGrandchildTarget>(new Target { Values = { ["key"] = "value" } });

        Assert.Equal("value", proxy.Get("key"));
    }

    [Fact]
    public void ProxyBindsToMethodsDeclaredOnTargetAndOnBaseInterface()
    {
        var target = new Target();
        var proxy = CreateProxy<IReaderWriter, IDerivedTarget>(target);

        proxy.Set("key", "value");

        Assert.Equal("value", proxy.Get("key"));
        Assert.Equal("derived", proxy.Describe());
    }

    [Fact]
    public void ProxyInheritingFromProxyBaseInterfaceBindsToTargetBaseInterface()
    {
        var proxy = CreateProxy<IReaderWriterChild, IDerivedTarget>(new Target { Values = { ["key"] = "value" } });

        Assert.True(proxy.Has("key"));
        Assert.False(proxy.Has("other"));
        Assert.Equal("value", proxy.Get("key"));
    }

    [Fact]
    public void ProxyParameterIsDuckTypedForMethodDeclaredOnBaseInterface()
    {
        var target = new Target();
        var proxy = CreateProxy<IKeyWriter, IDerivedTarget>(target);

        proxy.Put(new Key("key").DuckCast<IKey>()!, "value");

        Assert.Equal("value", target.Values["key"]);
    }

    [Fact]
    public void ProxyBindsToInterfaceOwnMethod()
    {
        var proxy = CreateProxy<IDescriber, IDerivedTarget>(new Target());

        Assert.Equal("derived", proxy.Describe());
    }

    [Fact]
    public void ProxyBindsToNonVirtualClassMethod()
    {
        var proxy = CreateProxy<IClassMethod, Target>(new Target());

        Assert.Equal("class:key", proxy.NotVirtual(new Key("key").DuckCast<IKey>()!));
    }

    [Fact]
    public void ProxyBindingFailsWhenNoInterfaceInTheHierarchyDeclaresTheMethod()
    {
        var result = DuckType.GetOrCreateProxyType(typeof(IMissingMethod), typeof(IDerivedTarget));

        Assert.False(result.Success);
    }

    private static TProxy CreateProxy<TProxy, TTarget>(TTarget instance)
        where TProxy : class
        where TTarget : class
    {
        // Same entry point CallTarget uses: the proxy is built from the declared type of the argument.
        return DuckType.CreateCache<TProxy>.CreateFrom(instance)!;
    }

    private sealed class Target : IGrandchildTarget
    {
        private readonly string _name = "class";

        public Dictionary<string, string> Values { get; } = [];

        public string? Get(string key) => Values.TryGetValue(key, out var value) ? value : null;

        public void Set(string key, string value) => Values[key] = value;

        public bool Has(string key) => Values.ContainsKey(key);

        public void Put(object key, string value) => Values[((Key)key).Value] = value;

        public string Describe() => "derived";

        public string NotVirtual(object key) => _name + ":" + ((Key)key).Value;
    }

    private sealed class Key(string value)
    {
        public string Value { get; } = value;
    }
}
