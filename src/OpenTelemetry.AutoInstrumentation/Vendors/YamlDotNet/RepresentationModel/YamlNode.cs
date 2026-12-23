// This file is part of YamlDotNet - A .NET library for YAML.
// Copyright (c) Antoine Aubry and contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of
// this software and associated documentation files (the "Software"), to deal in
// the Software without restriction, including without limitation the rights to
// use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
// of the Software, and to permit persons to whom the Software is furnished to do
// so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.CompilerServices;
using Vendors.YamlDotNet.Core;
using Vendors.YamlDotNet.Core.Events;

namespace Vendors.YamlDotNet.RepresentationModel
{
    /// <summary>
    /// Represents a single node in the YAML document.
    /// </summary>
    internal abstract class YamlNode
    {
        internal const int MaximumRecursionLevel = 1000;
        internal const string MaximumRecursionLevelReachedToStringValue = "WARNING! INFINITE RECURSION!";

        /// <summary>
        /// Gets or sets the anchor of the node.
        /// </summary>
        /// <value>The anchor.</value>
        public AnchorName Anchor { get; set; }

        /// <summary>
        /// Gets or sets the tag of the node.
        /// </summary>
        /// <value>The tag.</value>
        public TagName Tag { get; set; }

        /// <summary>
        /// Gets the position in the input stream where the event that originated the node starts.
        /// </summary>
        public Mark Start { get; private set; } = Mark.Empty;

        /// <summary>
        /// Gets the position in the input stream where the event that originated the node ends.
        /// </summary>
        public Mark End { get; private set; } = Mark.Empty;

        /// <summary>
        /// Loads the specified event.
        /// </summary>
        /// <param name="yamlEvent">The event.</param>
        /// <param name="state">The state of the document.</param>
        internal void Load(NodeEvent yamlEvent, DocumentLoadingState state)
        {
            Tag = yamlEvent.Tag;
            if (!yamlEvent.Anchor.IsEmpty)
            {
                Anchor = yamlEvent.Anchor;
                state.AddAnchor(this);
            }
            Start = yamlEvent.Start;
            End = yamlEvent.End;
        }

        /// <summary>
        /// Parses the node represented by the next event in <paramref name="parser" />.
        /// </summary>
        /// <returns>Returns the node that has been parsed.</returns>
        internal static YamlNode ParseNode(IParser parser, DocumentLoadingState state)
        {
            state.Nest();
            try
            {
                if (parser.Accept<Scalar>(out var _))
                {
                    return new YamlScalarNode(parser, state);
                }

                if (parser.Accept<SequenceStart>(out var _))
                {
                    return new YamlSequenceNode(parser, state);
                }

                if (parser.Accept<MappingStart>(out var _))
                {
                    return new YamlMappingNode(parser, state);
                }

                if (parser.TryConsume<AnchorAlias>(out var alias))
                {
                    return state.TryGetNode(alias.Value, out var node) ? node : new YamlAliasNode(alias.Value);
                }
            }
            finally
            {
                state.Unnest();
            }

            throw new ArgumentException("The current event is of an unsupported type.", nameof(parser));
        }

        /// <summary>
        /// Resolves the aliases that could not be resolved when the node was created.
        /// </summary>
        /// <param name="state">The state of the document.</param>
        internal abstract void ResolveAliases(DocumentLoadingState state);

        /// <summary>
        /// Saves the current node to the specified emitter.
        /// </summary>
        /// <param name="emitter">The emitter where the node is to be saved.</param>
        /// <param name="state">The state.</param>
        internal void Save(IEmitter emitter, EmitterState state)
        {
            if (!Anchor.IsEmpty && !state.EmittedAnchors.Add(Anchor))
            {
                emitter.Emit(new AnchorAlias(Anchor));
            }
            else
            {
                Emit(emitter, state);
            }
        }

        /// <summary>
        /// Saves the current node to the specified emitter.
        /// </summary>
        /// <param name="emitter">The emitter where the node is to be saved.</param>
        /// <param name="state">The state.</param>
        internal abstract void Emit(IEmitter emitter, EmitterState state);

        /// <summary>
        /// Accepts the specified visitor by calling the appropriate Visit method on it.
        /// </summary>
        /// <param name="visitor">
        /// A <see cref="IYamlVisitor"/>.
        /// </param>
        public abstract void Accept(IYamlVisitor visitor);

        public override string ToString()
        {
            var level = new RecursionLevel(MaximumRecursionLevel);
            return ToString(level);
        }

        internal abstract string ToString(RecursionLevel level);

        /// <summary>
        /// Gets all nodes from the document, starting on the current node.
        /// <see cref="MaximumRecursionLevelReachedException"/> is thrown if an infinite recursion is detected.
        /// </summary>
        public IEnumerable<YamlNode> AllNodes
        {
            get
            {
                var level = new RecursionLevel(MaximumRecursionLevel);
                return SafeAllNodes(level);
            }
        }

        /// <summary>
        /// When implemented, recursively enumerates all the nodes from the document, starting on the current node.
        /// If <see cref="RecursionLevel.Maximum"/> is reached, a <see cref="MaximumRecursionLevelReachedException"/> is thrown
        /// instead of continuing and crashing with a <see cref="StackOverflowException"/>.
        /// </summary>
        internal abstract IEnumerable<YamlNode> SafeAllNodes(RecursionLevel level);

        /// <summary>
        /// Computes the hash code of this node, guarding against cyclic object graphs.
        /// </summary>
        /// <param name="ancestors">
        /// The nodes currently being hashed on this path, tracked by reference identity (see
        /// <see cref="CreateAncestorTracker"/>). A node already present in the set is part of a
        /// cycle and contributes a constant hash code instead of recursing into its descendants,
        /// which guarantees termination.
        /// </param>
        /// <param name="depth">
        /// The current recursion depth, used as a secondary safety valve capped at
        /// <see cref="MaximumRecursionLevel"/>.
        /// </param>
        /// <remarks>
        /// Documents that use self-referencing anchors (e.g. <c>? &amp;a [*a]</c>) produce cyclic
        /// node graphs. Naive recursive hashing of such graphs overflows the stack; routing every
        /// descendant hash through this method keeps the computation finite. Subclasses that
        /// aggregate hashes of their children must participate in this protocol.
        /// </remarks>
        internal virtual int GetHashCode(HashSet<YamlNode> ancestors, int depth)
        {
            return GetHashCode();
        }

        /// <summary>
        /// Compares this node to <paramref name="other"/>, guarding against cyclic object graphs.
        /// </summary>
        /// <param name="other">The node to compare to.</param>
        /// <param name="path">
        /// The pairs of nodes currently being compared on this path, tracked by reference identity
        /// (see <see cref="CreateComparisonPath"/>). A pair already present in the path is part of
        /// a cycle and is presumed equal instead of being descended into again, which guarantees
        /// termination.
        /// </param>
        /// <remarks>
        /// Documents that use self-referencing anchors (e.g. <c>? &amp;a [*a]</c>) produce cyclic
        /// node graphs. Naive recursive comparison of such graphs overflows the stack; routing
        /// every descendant comparison through this method keeps it finite. Subclasses that compare
        /// their children must participate in this protocol.
        /// </remarks>
        internal virtual bool Equals(YamlNode? other, ComparisonPath path)
        {
            return Equals(other);
        }

        /// <summary>
        /// Creates the set used to track the pairs of nodes currently being compared.
        /// </summary>
        /// <remarks>
        /// Discrimination is by reference identity (see <see cref="NodePairIdentityComparer"/>)
        /// rather than by structural equality or hash code: comparing nodes must never call back
        /// into the structural equality of the very nodes it aggregates, because a cyclic graph
        /// would make that call infinite.
        /// </remarks>
        internal static ComparisonPath CreateComparisonPath()
        {
            return new ComparisonPath();
        }

        /// <summary>
        /// Tracks the pairs of nodes currently being compared during a cycle-guarded equality
        /// computation. Membership is decided by reference identity, so consulting the path never
        /// invokes a node's structural <see cref="Equals(object)"/> or <see cref="GetHashCode"/>.
        /// </summary>
        internal sealed class ComparisonPath
        {
            private readonly HashSet<NodePair> _pairs = new HashSet<NodePair>(NodePairIdentityComparer.Instance);

            /// <summary>
            /// Attempts to record the pair <paramref name="left"/>/<paramref name="right"/> as
            /// part of the current comparison path.
            /// </summary>
            /// <returns>
            /// <see langword="false"/> when the pair is already on the path, indicating that the
            /// comparison has re-entered nodes it is already comparing (a cycle).
            /// </returns>
            public bool TryAdd(YamlNode? left, YamlNode? right)
            {
                return _pairs.Add(new NodePair(left, right));
            }

            /// <summary>
            /// Removes a previously recorded pair from the current comparison path.
            /// </summary>
            public void Remove(YamlNode? left, YamlNode? right)
            {
                _pairs.Remove(new NodePair(left, right));
            }

            private readonly struct NodePair : IEquatable<NodePair>
            {
                public readonly YamlNode? Left;
                public readonly YamlNode? Right;

                public NodePair(YamlNode? left, YamlNode? right)
                {
                    Left = left;
                    Right = right;
                }

                public bool Equals(NodePair other)
                {
                    return ReferenceEquals(Left, other.Left) && ReferenceEquals(Right, other.Right);
                }

                public override bool Equals(object? obj)
                {
                    return obj is NodePair other && Equals(other);
                }

                public override int GetHashCode()
                {
                    return RuntimeHelpers.GetHashCode(Left) ^ RuntimeHelpers.GetHashCode(Right);
                }
            }

            /// <summary>
            /// Orders <see cref="NodePair"/> instances by the reference identity of their members,
            /// avoiding any call into a node's structural hash code.
            /// </summary>
            private sealed class NodePairIdentityComparer : IEqualityComparer<NodePair>
            {
                internal static readonly NodePairIdentityComparer Instance = new NodePairIdentityComparer();

                public bool Equals(NodePair x, NodePair y)
                {
                    return x.Equals(y);
                }

                public int GetHashCode(NodePair obj)
                {
                    return obj.GetHashCode();
                }
            }
        }

        /// <summary>
        /// Creates the set used to track the nodes on the path currently being hashed.
        /// </summary>
        /// <remarks>
        /// Discrimination is by <see cref="RuntimeHelpers.GetHashCode(YamlNode)"/> (reference
        /// identity) rather than by the node's own <see cref="GetHashCode"/>: computing a hash must
        /// never call back into the hash code of the very nodes it aggregates, because a cyclic
        /// graph would make that call infinite. Using the default comparer here would reintroduce
        /// exactly the recursion this protocol exists to prevent.
        /// </remarks>
        internal static HashSet<YamlNode> CreateAncestorTracker()
        {
            return new HashSet<YamlNode>(ReferenceIdentityComparer.Instance);
        }

        /// <summary>
        /// Compares <see cref="YamlNode"/> instances by reference identity, using a hash code that
        /// is intrinsic to the object and therefore immune to recursive overrides.
        /// </summary>
        private sealed class ReferenceIdentityComparer : IEqualityComparer<YamlNode>
        {
            internal static readonly ReferenceIdentityComparer Instance = new ReferenceIdentityComparer();

            public bool Equals(YamlNode? x, YamlNode? y)
            {
                return ReferenceEquals(x, y);
            }

            public int GetHashCode(YamlNode obj)
            {
                return RuntimeHelpers.GetHashCode(obj);
            }
        }

        /// <summary>
        /// Gets the type of node.
        /// </summary>
        public abstract YamlNodeType NodeType
        {
            get;
        }

        /// <summary>
        /// Performs an implicit conversion from <see cref="string"/> to <see cref="YamlNode"/>.
        /// </summary>
        /// <param name="value">The value.</param>
        /// <returns>The result of the conversion.</returns>
        public static implicit operator YamlNode(string value)
        {
            return new YamlScalarNode(value);
        }

        /// <summary>
        /// Performs an implicit conversion from string[] to <see cref="YamlNode"/>.
        /// </summary>
        /// <param name="sequence">The value.</param>
        /// <returns>The result of the conversion.</returns>
        public static implicit operator YamlNode(string[] sequence)
        {
            return new YamlSequenceNode(sequence.Select(i => (YamlNode)i));
        }

        /// <summary>
        /// Converts a <see cref="YamlScalarNode" /> to a string by returning its value.
        /// </summary>
        public static explicit operator string?(YamlNode node)
        {
            return node is YamlScalarNode scalar
                ? scalar.Value
                : throw new ArgumentException($"Attempted to convert a '{node.NodeType}' to string. This conversion is valid only for Scalars.");
        }

        /// <summary>
        /// Gets the nth element in a <see cref="YamlSequenceNode" />.
        /// </summary>
        public YamlNode this[int index]
        {
            get
            {
                return this is YamlSequenceNode sequence
                    ? sequence.Children[index]
                    : throw new ArgumentException($"Accessed '{NodeType}' with an invalid index: {index}. Only Sequences can be indexed by number.");
            }
        }

        /// <summary>
        /// Gets the value associated with a key in a <see cref="YamlMappingNode" />.
        /// </summary>
        public YamlNode this[YamlNode key]
        {
            get
            {
                return this is YamlMappingNode mapping
                    ? mapping.Children[key]
                    : throw new ArgumentException($"Accessed '{NodeType}' with an invalid index: {key}. Only Mappings can be indexed by key.");
            }
        }
    }
}
