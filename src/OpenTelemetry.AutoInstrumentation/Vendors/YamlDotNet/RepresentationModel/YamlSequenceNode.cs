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
using System.Diagnostics;
using Vendors.YamlDotNet.Core;
using Vendors.YamlDotNet.Core.Events;
using Vendors.YamlDotNet.Core.ObjectPool;
using Vendors.YamlDotNet.Serialization;
using static Vendors.YamlDotNet.Core.HashCode;

namespace Vendors.YamlDotNet.RepresentationModel
{
    /// <summary>
    /// Represents a sequence node in the YAML document.
    /// </summary>
    [DebuggerDisplay("Count = {children.Count}")]
    internal sealed class YamlSequenceNode : YamlNode, IEnumerable<YamlNode>, IYamlConvertible
    {
        private readonly List<YamlNode> children = [];

        /// <summary>
        /// Gets the collection of child nodes.
        /// </summary>
        /// <value>The children.</value>
        public IList<YamlNode> Children
        {
            get
            {
                return children;
            }
        }

        /// <summary>
        /// Gets or sets the maximum depth for reading the sequence node.
        /// </summary>
        public int MaxDepth { get; set; } = DocumentLoadingState.MaxReadDepthDefault;

        /// <summary>
        /// Gets or sets the style of the node.
        /// </summary>
        /// <value>The style.</value>
        public SequenceStyle Style { get; set; }


        /// <summary>
        /// Initializes a new instance of the <see cref="YamlSequenceNode"/> class.
        /// </summary>
        internal YamlSequenceNode(IParser parser, DocumentLoadingState state)
        {
            Load(parser, state);
        }

        private void Load(IParser parser, DocumentLoadingState state)
        {
            var sequence = parser.Consume<SequenceStart>();
            Load(sequence, state);
            Style = sequence.Style;

            var hasUnresolvedAliases = false;
            while (!parser.TryConsume<SequenceEnd>(out var _))
            {
                var child = ParseNode(parser, state);
                children.Add(child);
                hasUnresolvedAliases |= child is YamlAliasNode;
            }

            if (hasUnresolvedAliases)
            {
                state.AddNodeWithUnresolvedAliases(this);
            }
        }

        /// <summary>
        /// Initializes a new instance of the <see cref="YamlSequenceNode"/> class.
        /// </summary>
        public YamlSequenceNode()
        {
        }

        /// <summary>
        /// Initializes a new instance of the <see cref="YamlSequenceNode"/> class.
        /// </summary>
        public YamlSequenceNode(params YamlNode[] children)
            : this((IEnumerable<YamlNode>)children)
        {
        }

        /// <summary>
        /// Initializes a new instance of the <see cref="YamlSequenceNode"/> class.
        /// </summary>
        public YamlSequenceNode(IEnumerable<YamlNode> children)
        {
            foreach (var child in children)
            {
                this.children.Add(child);
            }
        }

        /// <summary>
        /// Adds the specified child to the <see cref="Children"/> collection.
        /// </summary>
        /// <param name="child">The child.</param>
        public void Add(YamlNode child)
        {
            children.Add(child);
        }

        /// <summary>
        /// Adds a scalar node to the <see cref="Children"/> collection.
        /// </summary>
        /// <param name="child">The child.</param>
        public void Add(string child)
        {
            children.Add(new YamlScalarNode(child));
        }

        /// <summary>
        /// Resolves the aliases that could not be resolved when the node was created.
        /// </summary>
        /// <param name="state">The state of the document.</param>
        internal override void ResolveAliases(DocumentLoadingState state)
        {
            for (var i = 0; i < children.Count; ++i)
            {
                if (children[i] is YamlAliasNode)
                {
                    children[i] = state.GetNode(children[i].Anchor!, children[i].Start, children[i].End);
                }
            }
        }

        /// <summary>
        /// Saves the current node to the specified emitter.
        /// </summary>
        /// <param name="emitter">The emitter where the node is to be saved.</param>
        /// <param name="state">The state.</param>
        internal override void Emit(IEmitter emitter, EmitterState state)
        {
            emitter.Emit(new SequenceStart(Anchor, Tag, Tag.IsEmpty, Style));
            foreach (var node in children)
            {
                node.Save(emitter, state);
            }
            emitter.Emit(new SequenceEnd());
        }

        /// <summary>
        /// Accepts the specified visitor by calling the appropriate Visit method on it.
        /// </summary>
        /// <param name="visitor">
        /// A <see cref="IYamlVisitor"/>.
        /// </param>
        public override void Accept(IYamlVisitor visitor)
        {
            visitor.Visit(this);
        }

        /// <summary />
        /// <remarks>
        /// The comparison tolerates cyclic object graphs, which documents with self-referencing
        /// anchors can produce (e.g. <c>? &amp;a [*a]</c>): a pair of nodes that is already being
        /// compared on the current path is presumed equal instead of being descended into again,
        /// so the method always terminates instead of overflowing the stack. Differences outside
        /// the cycle are still detected.
        /// </remarks>
        public override bool Equals(object? obj)
        {
            return Equals(obj as YamlSequenceNode, YamlNode.CreateComparisonPath());
        }

        internal override bool Equals(YamlNode? other, YamlNode.ComparisonPath path)
        {
            var otherSequence = other as YamlSequenceNode;
            if (otherSequence == null
                || !Equals(Tag, otherSequence.Tag)
                || children.Count != otherSequence.children.Count)
            {
                return false;
            }

            if (!path.TryAdd(this, otherSequence))
            {
                // Cycle detected: this pair is already being compared further up the stack.
                // Presume equality so the comparison terminates (see YamlNode.ComparisonPath).
                return true;
            }

            try
            {
                for (var i = 0; i < children.Count; ++i)
                {
                    if (!children[i].Equals(otherSequence.children[i], path))
                    {
                        return false;
                    }
                }
            }
            finally
            {
                path.Remove(this, otherSequence);
            }

            return true;
        }

        /// <summary>
        /// Serves as a hash function for a particular type.
        /// </summary>
        /// <remarks>
        /// The computation tolerates cyclic object graphs, which documents with self-referencing
        /// anchors can produce (e.g. <c>? &amp;a [*a]</c>): a node that is already being hashed on
        /// the current path contributes a constant instead of being descended into again, so the
        /// method always terminates instead of overflowing the stack. Ancestor tracking discriminates
        /// nodes by reference identity and therefore never invokes a node's own (possibly recursive)
        /// hash code while computing this one.
        /// </remarks>
        /// <returns>
        /// A hash code for the current <see cref="T:System.Object"/>.
        /// </returns>
        public override int GetHashCode()
        {
            return GetHashCode(YamlNode.CreateAncestorTracker(), 0);
        }

        internal override int GetHashCode(HashSet<YamlNode> ancestors, int depth)
        {
            if (depth > YamlNode.MaximumRecursionLevel)
            {
                // Secondary safety valve, mirroring the AllNodes/ToString behavior: extraordinarily
                // deep graphs degrade to a constant instead of overflowing the stack.
                return 0;
            }

            if (!ancestors.Add(this))
            {
                // Cycle detected: this node is already on the path being computed. Treat the
                // back-edge as a constant so hashing terminates gracefully.
                return 0;
            }

            var hashCode = 0;
            try
            {
                foreach (var item in children)
                {
                    hashCode = CombineHashCodes(hashCode, item.GetHashCode(ancestors, depth + 1));
                }
                hashCode = CombineHashCodes(hashCode, Tag);
            }
            finally
            {
                ancestors.Remove(this);
            }

            return hashCode;
        }

        /// <summary>
        /// Recursively enumerates all the nodes from the document, starting on the current node,
        /// and throwing <see cref="MaximumRecursionLevelReachedException"/>
        /// if <see cref="RecursionLevel.Maximum"/> is reached.
        /// </summary>
        internal override IEnumerable<YamlNode> SafeAllNodes(RecursionLevel level)
        {
            level.Increment(Start, End);
            yield return this;
            foreach (var child in children)
            {
                foreach (var node in child.SafeAllNodes(level))
                {
                    yield return node;
                }
            }
            level.Decrement();
        }

        /// <summary>
        /// Gets the type of node.
        /// </summary>
        public override YamlNodeType NodeType
        {
            get { return YamlNodeType.Sequence; }
        }

        /// <summary>
        /// Returns a <see cref="string"/> that represents this instance.
        /// </summary>
        /// <returns>
        /// A <see cref="string"/> that represents this instance.
        /// </returns>
        internal override string ToString(RecursionLevel level)
        {
            if (!level.TryIncrement())
            {
                return MaximumRecursionLevelReachedToStringValue;
            }

            using var textBuilder = StringBuilderPool.Rent();
            var text = textBuilder.Builder;
            text.Append("[ ");

            foreach (var child in children)
            {
                if (text.Length > 2)
                {
                    text.Append(", ");
                }
                text.Append(child.ToString(level));
            }

            text.Append(" ]");

            level.Decrement();

            return text.ToString();
        }

        #region IEnumerable<YamlNode> Members

        /// <summary />
        public IEnumerator<YamlNode> GetEnumerator()
        {
            return Children.GetEnumerator();
        }

        #endregion

        #region IEnumerable Members

        System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator()
        {
            return GetEnumerator();
        }

        #endregion

        void IYamlConvertible.Read(IParser parser, Type expectedType, ObjectDeserializer nestedObjectDeserializer)
        {
            Load(parser, new DocumentLoadingState(MaxDepth));
        }

        void IYamlConvertible.Write(IEmitter emitter, ObjectSerializer nestedObjectSerializer)
        {
            Emit(emitter, new EmitterState());
        }
    }
}
