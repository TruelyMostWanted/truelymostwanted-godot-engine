using System;

namespace Godot
{
    public partial class ToonDeserializer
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
        /// Loads TOON text into a <typeparamref name="T"/>. A collection such as
        /// <c>Godot.Collections.Array&lt;Item&gt;</c> builds the typed target and fills it.
        /// On an invalid text it prints the error with its line and returns <see langword="default"/>.
        /// A load that worked although data is doubtful, such as a wrong number of rows that was allowed, prints one warning.
        /// </summary>
        public static T Deserialize<T>(string text, ToonOptions options = null)
        {
            // The calls of the engine print the error and the warning.
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                return DeserializeInto(text, Variant.From(target), options) == Error.Ok ? target : default;
            }
            Variant value = Deserialize(text, TypeOf<T>(), options);
            return value.VariantType == Variant.Type.Nil ? default : value.As<T>();
        }

        /// <summary>
        /// Loads TOON text into a <typeparamref name="T"/> and returns <see langword="true"/> when it worked.
        /// The <see cref="DataResult"/> has the error, its line and the warnings. Never prints.
        /// </summary>
        public static bool TryDeserialize<T>(string text, out T value, out DataResult result, ToonOptions options = null)
        {
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                result = TryDeserializeInto(text, Variant.From(target), options);
                value = result.IsOk() ? target : default;
                return result.IsOk();
            }
            result = TryDeserialize(text, TypeOf<T>(), options);
            value = result.IsOk() ? result.GetValue().As<T>() : default;
            return result.IsOk();
        }
    }
}
