using System;

namespace Godot
{
    public partial class BinaryRecordDeserializer
    {
        private static Variant TypeOf<T>()
        {
            // A Godot object type is named by its (global) class name; other types by their Variant type.
            if (typeof(GodotObject).IsAssignableFrom(typeof(T)))
            {
                return typeof(T).Name;
            }
            return (long)GD.TypeToVariantType(typeof(T));
        }

        private static bool IsCollection(Type type)
        {
            return type.IsGenericType && (type.GetGenericTypeDefinition() == typeof(Collections.Array<>) ||
                type.GetGenericTypeDefinition() == typeof(Collections.Dictionary<,>));
        }

        /// <summary>
        /// Reads the bytes of a binary layout file into a <typeparamref name="T"/>. A collection such as
        /// <c>Godot.Collections.Array&lt;Item&gt;</c> builds the typed target and fills it.
        /// Prints the error and returns <see langword="default"/> on failure.
        /// </summary>
        public static T Deserialize<T>(byte[] bytes, BinaryLayout layout, BinaryRecordOptions options = null)
        {
            if (TryDeserialize(bytes, out T value, out DataResult result, layout, options))
            {
                return value;
            }
            GD.PushError($"BinaryRecordDeserializer: {result.GetErrorMessage()}");
            return default;
        }

        /// <summary>
        /// Reads the bytes of a binary layout file into a <typeparamref name="T"/> and returns a
        /// <see cref="DataResult"/> with the error, its record and the warnings. Never prints.
        /// </summary>
        public static bool TryDeserialize<T>(byte[] bytes, out T value, out DataResult result, BinaryLayout layout, BinaryRecordOptions options = null)
        {
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                result = TryDeserializeInto(bytes, Variant.From(target), layout, options);
                value = result.IsOk() ? target : default;
                return result.IsOk();
            }
            result = TryDeserialize(bytes, TypeOf<T>(), layout, options);
            if (!result.IsOk())
            {
                value = default;
                return false;
            }
            value = result.GetValue().As<T>();
            return true;
        }
    }
}
