// SPDX-License-Identifier: MIT
// Public Composition introspection, confined to visuals owned by this reference.
using Microsoft.UI.Composition;

namespace WinuiRef;

static class CompositionDetails {
    public static object Read(Visual visual)
    {
        int remaining = 512;
        return ReadVisual(visual, 0, ref remaining);
    }

    static object ReadVisual(Visual visual, int depth, ref int remaining)
    {
        if (depth >= 32 || --remaining < 0) return new { truncated = true, reason = "Composition traversal bound reached" };
        var children = new List<object>();
        if (visual is ContainerVisual container)
            foreach (var child in container.Children) children.Add(ReadVisual(child, depth + 1, ref remaining));
        return new { type = visual.GetType().Name,
                     size = new[] { visual.Size.X, visual.Size.Y },
                     offset = new[] { visual.Offset.X, visual.Offset.Y, visual.Offset.Z },
                     scale = new[] { visual.Scale.X, visual.Scale.Y, visual.Scale.Z },
                     opacity = visual.Opacity,
                     transformMatrix = Matrix(visual.TransformMatrix),
                     shapes = visual is ShapeVisual shape ? shape.Shapes.Select(value => Shape(value)).ToArray() : null,
                     clip = Clip(visual.Clip),
                     brush = visual is SpriteVisual sprite ? Brush(sprite.Brush) : null,
                     children };
    }

    static float[] Matrix(System.Numerics.Matrix4x4 m) =>
        new[] { m.M11, m.M12, m.M13, m.M14, m.M21, m.M22, m.M23, m.M24,
                m.M31, m.M32, m.M33, m.M34, m.M41, m.M42, m.M43, m.M44 };

    static float[] Matrix(System.Numerics.Matrix3x2 m) =>
        new[] { m.M11, m.M12, m.M21, m.M22, m.M31, m.M32 };

    static object Shape(CompositionShape shape, int depth = 0)
    {
        if (depth >= 8) return new { truncated = true };
        var result = new Dictionary<string, object> {
            ["type"] = shape.GetType().Name, ["transformMatrix"] = Matrix(shape.TransformMatrix),
            ["offset"] = new[] { shape.Offset.X, shape.Offset.Y },
            ["scale"] = new[] { shape.Scale.X, shape.Scale.Y }
        };
        if (shape is CompositionContainerShape container)
            result["shapes"] = container.Shapes.Select(value => Shape(value, depth + 1)).ToArray();
        if (shape is CompositionSpriteShape sprite) {
            result["geometry"] = Geometry(sprite.Geometry);
            result["fill"] = Brush(sprite.FillBrush);
            result["stroke"] = Brush(sprite.StrokeBrush);
            result["strokeWidth"] = sprite.StrokeThickness;
            result["strokeNonScaling"] = sprite.IsStrokeNonScaling;
            result["startCap"] = sprite.StrokeStartCap.ToString();
            result["endCap"] = sprite.StrokeEndCap.ToString();
            result["join"] = sprite.StrokeLineJoin.ToString();
        }
        return result;
    }

    static object Geometry(CompositionGeometry geometry) => geometry switch {
        null => null,
        CompositionPathGeometry path => new { type = geometry.GetType().Name, trimStart = path.TrimStart,
            trimEnd = path.TrimEnd, trimOffset = path.TrimOffset, source = path.Path?.GetType().Name },
        CompositionEllipseGeometry ellipse => new { type = geometry.GetType().Name,
            center = new[] { ellipse.Center.X, ellipse.Center.Y }, radius = new[] { ellipse.Radius.X, ellipse.Radius.Y } },
        _ => new { type = geometry.GetType().Name }
    };

    static object Clip(CompositionClip clip) => clip switch {
        null => null,
        RectangleClip rectangle => new { type = clip.GetType().Name, bounds = new[] { rectangle.Left, rectangle.Top, rectangle.Right, rectangle.Bottom },
                                         radii = new[] { rectangle.TopLeftRadius.X, rectangle.TopLeftRadius.Y, rectangle.TopRightRadius.X, rectangle.TopRightRadius.Y, rectangle.BottomRightRadius.X,
                                                         rectangle.BottomRightRadius.Y, rectangle.BottomLeftRadius.X, rectangle.BottomLeftRadius.Y } },
        InsetClip inset => new { type = clip.GetType().Name, insets = new[] { inset.LeftInset, inset.TopInset, inset.RightInset, inset.BottomInset } },
        CompositionGeometricClip geometric => new { type = clip.GetType().Name, geometryType = geometric.Geometry?.GetType().Name },
        _ => new { type = clip.GetType().Name, properties = "not exported" }
    };

    static object Brush(CompositionBrush brush, int depth = 0) =>
        depth >= 8 ? new { truncated = true } :
                     brush
            switch { null => null, CompositionColorBrush solid => new { type = brush.GetType().Name, color = $"#{solid.Color.R:x2}{solid.Color.G:x2}{solid.Color.B:x2}{solid.Color.A:x2}" },
                     CompositionMaskBrush mask => new { type = brush.GetType().Name, source = Brush(mask.Source, depth + 1), mask = Brush(mask.Mask, depth + 1) },
                     _ => new { type = brush.GetType().Name, properties = "not exported" } };
}
