using System.Runtime.InteropServices;
using static Musikcore.Interop;
using P = Musikcore.TrackPredicate;

namespace Musikcore;

public sealed unsafe partial class Context
{
    // Inputs are borrowed only until submission returns. Keep the UTF-8 strings
    // and pinned node array alive for that call, including immediate failures.
    private sealed class PredicateTree : IDisposable
    {
        private readonly List<nint> strings = [];

        internal nint Store(string text)
        {
            ArgumentNullException.ThrowIfNull(text);
            var pointer = AllocateUtf8(text).Data;
            strings.Add(pointer);
            return pointer;
        }

        public void Dispose()
        {
            foreach (var text in strings) Marshal.FreeCoTaskMem(text);
            strings.Clear();
        }

        internal NativeNode[] Flatten(TrackPredicateQuery query)
        {
            ArgumentNullException.ThrowIfNull(query);
            if (query.MaxTracks is <= 0) throw new ArgumentOutOfRangeException(nameof(query.MaxTracks));

            var nodes = new List<NativeNode>();
            var stack = new Stack<P>();
            stack.Push(query.Predicate);
            while (stack.TryPop(out var item))
            {
                ArgumentNullException.ThrowIfNull(item);
                var node = new NativeNode();
                switch (item)
                {
                    case P.All group:
                        Group(GroupOp.All, group.Children);
                        break;
                    case P.Any group:
                        Group(GroupOp.Any, group.Children);
                        break;
                    case P.Not not:
                        node.Op = (uint)GroupOp.Not;
                        node.Children = 1;
                        stack.Push(not.Child);
                        break;
                    case P.MatchAll:
                        node.Op = (uint)GroupOp.MatchAll;
                        break;
                    case P.Missing missing:
                        node.Op = (uint)PredicateComparison.Missing;
                        node.Field = Store(missing.Field);
                        break;
                    case P.Text { Comparison: PredicateComparison.Missing } or P.Number { Comparison: PredicateComparison.Missing }:
                        throw new ArgumentException("Use TrackPredicate.Missing without a value.", nameof(query));
                    case P.Text text:
                        node.Op = (uint)text.Comparison;
                        node.Field = Store(text.Field);
                        node.Text = Store(text.Value);
                        break;
                    case P.Number number:
                        node.Op = (uint)number.Comparison;
                        node.Field = Store(number.Field);
                        node.Number = number.Value;
                        break;
                    default:
                        throw new ArgumentException("Unsupported predicate.", nameof(query));
                }
                nodes.Add(node);

                void Group(GroupOp op, IReadOnlyList<P> children)
                {
                    ArgumentNullException.ThrowIfNull(children);
                    node.Op = (uint)op;
                    node.Children = (uint)children.Count;
                    for (int i = children.Count - 1; i >= 0; --i) stack.Push(children[i]);
                }
            }
            return nodes.ToArray();
        }

        internal static NativePredicateQuery Query(TrackPredicateQuery query, NativeNode* nodes, int count) => new()
        {
            Size = (uint)sizeof(NativePredicateQuery),
            Nodes = nodes,
            Count = (nuint)count,
            Order = query.Order,
            MaxTracks = (uint)(query.MaxTracks ?? 0)
        };

        // Read preorder in reverse. The next N complete subtrees are the
        // current group's immediate children in their original sibling order.
        internal static TrackPredicateQuery Read(NativePredicateQuery query)
        {
            var stack = new Stack<P>();
            for (int i = checked((int)query.Count) - 1; i >= 0; --i)
            {
                var node = query.Nodes[i];
                if (node.Children > stack.Count) throw new InvalidDataException("Truncated predicate.");
                switch (node.Op)
                {
                    case (uint)GroupOp.All or (uint)GroupOp.Any when node.Children > 0:
                        var children = new P[node.Children];
                        for (int j = 0; j < children.Length; j++) children[j] = stack.Pop();
                        stack.Push(node.Op == (uint)GroupOp.All ? new P.All(children) : new P.Any(children));
                        break;
                    case (uint)GroupOp.Not when node.Children == 1:
                        stack.Push(new P.Not(stack.Pop()));
                        break;
                    case (uint)GroupOp.MatchAll when node.Children == 0:
                        stack.Push(new P.MatchAll());
                        break;
                    default:
                        var comparison = (PredicateComparison)node.Op;
                        if (node.Children != 0 || !Enum.IsDefined(comparison))
                            throw new InvalidDataException("Invalid comparison.");
                        var key = Marshal.PtrToStringUTF8(node.Field) ?? throw new InvalidDataException("Missing field.");
                        stack.Push(comparison == PredicateComparison.Missing ? new P.Missing(key) :
                            node.Text == 0 ? new P.Number(key, comparison, node.Number) :
                            new P.Text(key, comparison, Marshal.PtrToStringUTF8(node.Text)!));
                        break;
                }
            }
            if (stack.Count != 1) throw new InvalidDataException("Expected a single root predicate.");
            return new(stack.Pop(), query.Order, query.MaxTracks == 0 ? null : checked((int)query.MaxTracks));
        }
    }
}
