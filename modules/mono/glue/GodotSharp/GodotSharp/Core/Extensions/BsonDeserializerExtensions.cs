using System;

namespace Godot
{
    public partial class BsonDeserializer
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
        /// Reads BSON bytes into a <typeparamref name="T"/>. A collection such as
        /// <c>Godot.Collections.Array&lt;Item&gt;</c> builds the typed target and fills it.
        /// Prints the error and returns <see langword="default"/> on failure.
        /// A load that worked although data is doubtful, such as a field that stands twice, prints one warning.
        /// </summary>
        public static T Deserialize<T>(byte[] bytes, BsonOptions options = null)
        {
            // The calls of the engine print the error and the warning.
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                return DeserializeInto(bytes, Variant.From(target), options) == Error.Ok ? target : default;
            }
            Variant value = Deserialize(bytes, TypeOf<T>(), options);
            return value.VariantType == Variant.Type.Nil ? default : value.As<T>();
        }

        /// <summary>
        /// Reads BSON bytes into a <typeparamref name="T"/> and returns a
        /// <see cref="DataResult"/> with the error, its record and the warnings. Never prints.
        /// </summary>
        public static bool TryDeserialize<T>(byte[] bytes, out T value, out DataResult result, BsonOptions options = null)
        {
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                result = TryDeserializeInto(bytes, Variant.From(target), options);
                value = result.IsOk() ? target : default;
                return result.IsOk();
            }
            result = TryDeserialize(bytes, TypeOf<T>(), options);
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
