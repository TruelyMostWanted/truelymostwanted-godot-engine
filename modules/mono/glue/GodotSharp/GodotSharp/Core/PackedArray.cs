using System;
using System.Diagnostics;
using System.Threading;
using Godot.NativeInterop;

#nullable enable

namespace Godot.Collections
{
    /// <summary>
    /// Read-only view of the elements of a packed array held by the engine.
    /// It shares the buffer and never copies it. Dispose it as soon as the data is read.
    /// </summary>
    /// <remarks>
    /// <para>
    /// The only way to get a view is <see cref="Variant.AsPackedArray{T}"/>. The view holds
    /// its own reference to the buffer, so the <see cref="Variant"/> it came from is disposed
    /// separately.
    /// </para>
    /// <para>
    /// <typeparamref name="T"/> must be the element type of the packed array:
    /// <see langword="byte"/> (<c>PackedByteArray</c>), <see langword="int"/> (<c>PackedInt32Array</c>),
    /// <see langword="long"/> (<c>PackedInt64Array</c>), <see langword="float"/> (<c>PackedFloat32Array</c>),
    /// <see langword="double"/> (<c>PackedFloat64Array</c>), <see cref="Vector2"/>, <see cref="Vector3"/>,
    /// <see cref="Vector4"/> or <see cref="Color"/>. <c>PackedStringArray</c> has no view.
    /// </para>
    /// <para>
    /// The view is a snapshot: while it lives, the engine copies the whole buffer before its
    /// next write and the view keeps the old values. After that write the engine owns a new
    /// buffer alone, so one kept view costs one copy, not one per frame; the view then holds a
    /// stale second buffer of the same size until it is disposed. A copy per frame needs a new
    /// view each frame. A view that is not disposed keeps the stale buffer until its finalizer
    /// runs, and the editor and debug exports then print a warning once per <typeparamref name="T"/>. Engine code that took a raw
    /// pointer to the buffer before the view existed and still writes through it is the
    /// exception: the view may then show changed or torn values, the memory stays valid.
    /// </para>
    /// <para>
    /// Creating, reading and disposing a view is allowed on any thread, and any number of
    /// threads may read one view. Disposing a view while another thread still reads one of
    /// its spans is undefined behavior. The engine disposes every view that is still alive
    /// when it unloads the C# assemblies (shutdown; in the editor also a reload of the assemblies).
    /// </para>
    /// <para>
    /// A view is not a <see cref="Variant"/> type: it cannot be exported, converted with
    /// <see cref="Variant.As{T}"/> or passed to <see cref="Variant.From{T}"/>.
    /// </para>
    /// </remarks>
    /// <typeparam name="T">The element type of the packed array.</typeparam>
    public sealed unsafe class PackedArray<T> : IDisposable
        where T : unmanaged
    {
        // Holds one reference on the engine buffer while `_disposed` is 0.
        private godot_packed_array _native;
        private int _count;

        // 1 before the view owns its reference and after the release, 0 in between.
        private int _disposed;

        // Set last in the creation, so that engine shutdown disposes the view.
        private WeakReference<IDisposable>? _weakReferenceToSelf;

#if DEBUG
        private static int _finalizerWarningPrinted;
#endif

        private PackedArray()
        {
            // Nothing is owned yet: a release of this object does nothing.
            _disposed = 1;
        }

        internal static PackedArray<T> CreateFromVariant(in godot_variant variant)
        {
            Debug.Assert(sizeof(godot_packed_array) == sizeof(godot_packed_int64_array));

            // The type must match exactly: the engine would convert any other array into a copy.
            Variant.Type expectedType = GetVariantType();
            if (expectedType == Variant.Type.Nil || variant.Type != expectedType)
            {
                throw new InvalidCastException(
                    $"Cannot view a Variant of type {variant.Type} as PackedArray<{typeof(T).Name}>.");
            }

            return Adopt(NewReference(variant));
        }

        /// <summary>
        /// Creates a view that takes over the reference <paramref name="native"/> already holds,
        /// such as the return value of a ptrcall, without adding one.
        /// Used by the generated <c>…Packed()</c> methods; <paramref name="native"/> must be a
        /// packed array of the element type <typeparamref name="T"/>.
        /// </summary>
        internal static PackedArray<T> CreateTakingOwnership(godot_packed_array native)
        {
            Debug.Assert(GetVariantType() != Variant.Type.Nil);
            return Adopt(native);
        }

        // Takes over the one reference `native` holds: it is either kept by the returned view
        // or released before this method throws.
        private static PackedArray<T> Adopt(godot_packed_array native)
        {
            PackedArray<T> view;
            try
            {
                view = new PackedArray<T>();
            }
            catch
            {
                Destroy(native);
                throw;
            }

            // Read the 64-bit size field itself: the `Size` of the interop structs truncates it.
            ulong size = native._ptr != null ?
                *(ulong*)((byte*)native._ptr - Marshaling.DataOffset + Marshaling.SizeOffset) :
                0;
            if (size > int.MaxValue)
            {
                Destroy(native);
                throw new OverflowException(
                    $"The packed array has {size} elements, more than a PackedArray<{typeof(T).Name}> can hold.");
            }

            // None of the next three lines can throw. From then on the view owns the reference
            // and only its release gives it back.
            view._native = native;
            view._count = (int)size;
            view._disposed = 0;

            try
            {
                view._weakReferenceToSelf = DisposablesTracker.RegisterDisposable(view);
            }
            catch
            {
                view.Dispose();
                throw;
            }

            return view;
        }

        /// <summary>
        /// Number of elements. Fixed for the lifetime of the view.
        /// </summary>
        /// <exception cref="ObjectDisposedException">The view was disposed.</exception>
        public int Count
        {
            get
            {
                ThrowIfDisposed();
                return _count;
            }
        }

        /// <summary>
        /// Returns the elements without a copy.
        /// </summary>
        /// <remarks>
        /// The span is a raw pointer into the engine buffer and keeps nothing alive. It is valid
        /// only while this instance is reachable and not disposed: do not call this method on a
        /// temporary, and without <see langword="using"/> call <see cref="GC.KeepAlive(object)"/>
        /// with the view after the last read. Reading a span after <see cref="Dispose"/>, or
        /// after the view became unreachable, is a use-after-free that C# cannot detect.
        /// </remarks>
        /// <exception cref="ObjectDisposedException">The view was disposed.</exception>
        /// <returns>A span over the elements of the engine buffer; empty for an empty packed array.</returns>
        public ReadOnlySpan<T> AsReadOnlySpan()
        {
            ThrowIfDisposed();
            return new ReadOnlySpan<T>(_native._ptr, _count);
        }

        private void ThrowIfDisposed()
        {
            // Not ObjectDisposedException.ThrowIf(): it prints the assembly-qualified name of the generic type.
#pragma warning disable CA1513 // Use ObjectDisposedException throw helper
            if (Volatile.Read(ref _disposed) != 0)
                throw new ObjectDisposedException($"PackedArray<{typeof(T).Name}>");
#pragma warning restore CA1513
        }

        ~PackedArray()
        {
            Release(finalizing: true);
        }

        /// <summary>
        /// Releases the reference to the buffer. Every span obtained before becomes invalid.
        /// Calling it again does nothing.
        /// </summary>
        public void Dispose()
        {
            Release(finalizing: false);
            GC.SuppressFinalize(this);
        }

        private void Release(bool finalizing)
        {
            if (Interlocked.Exchange(ref _disposed, 1) != 0)
                return;

            // The field is cleared first: a reader that races this release, which is undefined,
            // then fails on a null pointer instead of reading freed memory.
            // The pointer decides, not the count: an empty array that reserved a buffer holds a reference too.
            godot_packed_array native = _native;
            _native = default;
            Destroy(native);

            if (_weakReferenceToSelf != null)
                DisposablesTracker.UnregisterDisposable(_weakReferenceToSelf);

#if DEBUG
            if (finalizing)
                WarnNotDisposed();
#endif
        }

#if DEBUG
        private void WarnNotDisposed()
        {
            if (Interlocked.Exchange(ref _finalizerWarningPrinted, 1) != 0)
                return;

            try
            {
                // Not GD.PushWarning(): it reads a project setting, and this is the finalizer thread.
                using godot_string message = Marshaling.ConvertStringToNative(
                    $"PackedArray<{typeof(T).Name}> ({_count} elements) was not disposed. Call Dispose() or use 'using'; until then the engine copies the buffer on its next write.");
                using godot_string function = Marshaling.ConvertStringToNative("PackedArray.Finalize");
                using godot_string file = Marshaling.ConvertStringToNative(string.Empty);
                NativeFuncs.godotsharp_err_print_error(function, file, 0, message,
                    p_type: godot_error_handler_type.ERR_HANDLER_WARNING);
            }
            catch
            {
                // An exception on the finalizer thread ends the process.
            }
        }
#endif

        private static Variant.Type GetVariantType()
        {
            if (typeof(T) == typeof(byte))
                return Variant.Type.PackedByteArray;
            if (typeof(T) == typeof(int))
                return Variant.Type.PackedInt32Array;
            if (typeof(T) == typeof(long))
                return Variant.Type.PackedInt64Array;
            if (typeof(T) == typeof(float))
                return Variant.Type.PackedFloat32Array;
            if (typeof(T) == typeof(double))
                return Variant.Type.PackedFloat64Array;
            if (typeof(T) == typeof(Vector2))
                return Variant.Type.PackedVector2Array;
            if (typeof(T) == typeof(Vector3))
                return Variant.Type.PackedVector3Array;
            if (typeof(T) == typeof(Vector4))
                return Variant.Type.PackedVector4Array;
            if (typeof(T) == typeof(Color))
                return Variant.Type.PackedColorArray;

            return Variant.Type.Nil;
        }

        // The caller has checked that the Variant holds the packed array type of `T`,
        // so the engine returns its array with one more reference and never a converted copy.
        private static godot_packed_array NewReference(in godot_variant variant)
        {
            if (typeof(T) == typeof(byte))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_byte_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(int))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_int32_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(long))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_int64_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(float))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_float32_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(double))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_float64_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(Vector2))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_vector2_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(Vector3))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_vector3_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(Vector4))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_vector4_array(variant);
                return *(godot_packed_array*)&typed;
            }

            if (typeof(T) == typeof(Color))
            {
                var typed = NativeFuncs.godotsharp_variant_as_packed_color_array(variant);
                return *(godot_packed_array*)&typed;
            }

            return default;
        }

        // `native` is a copy on the stack; the typed Dispose() does nothing for a null pointer.
        private static void Destroy(godot_packed_array native)
        {
            if (typeof(T) == typeof(byte))
                ((godot_packed_byte_array*)&native)->Dispose();
            else if (typeof(T) == typeof(int))
                ((godot_packed_int32_array*)&native)->Dispose();
            else if (typeof(T) == typeof(long))
                ((godot_packed_int64_array*)&native)->Dispose();
            else if (typeof(T) == typeof(float))
                ((godot_packed_float32_array*)&native)->Dispose();
            else if (typeof(T) == typeof(double))
                ((godot_packed_float64_array*)&native)->Dispose();
            else if (typeof(T) == typeof(Vector2))
                ((godot_packed_vector2_array*)&native)->Dispose();
            else if (typeof(T) == typeof(Vector3))
                ((godot_packed_vector3_array*)&native)->Dispose();
            else if (typeof(T) == typeof(Vector4))
                ((godot_packed_vector4_array*)&native)->Dispose();
            else if (typeof(T) == typeof(Color))
                ((godot_packed_color_array*)&native)->Dispose();
        }
    }
}
