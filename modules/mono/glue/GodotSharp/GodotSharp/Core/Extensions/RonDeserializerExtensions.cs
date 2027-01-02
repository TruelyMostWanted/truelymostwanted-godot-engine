using System;

namespace Godot
{
    public partial class RonDeserializer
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
        /// Reads RON text into a <typeparamref name="T"/>. A collection such as
        /// <c>Godot.Collections.Array&lt;Item&gt;</c> builds the typed target and fills it.
        /// Prints the error and returns <see langword="default"/> on failure.
        /// <code>
        /// var enemies = RonDeserializer.Deserialize&lt;Godot.Collections.Array&lt;Enemy&gt;&gt;(text: text, options: options);
        /// </code>
        /// </summary>
        public static T Deserialize<T>(string text, RonOptions options = null)
        {
            if (TryDeserialize(text, out T value, out DataResult result, options))
            {
                return value;
            }
            string variable = result.GetErrorVariable();
            string place = string.IsNullOrEmpty(variable) ? "" : variable + ": ";
            GD.PushError($"RonDeserializer: {place}{result.GetErrorMessage()}");
            return default;
        }

        /// <summary>
        /// Reads RON text into a <typeparamref name="T"/> and returns a <see cref="DataResult"/> with the error, its
        /// line and the warnings. Never prints.
        /// <code>
        /// bool worked = RonDeserializer.TryDeserialize(text: text, value: out Enemy enemy, result: out DataResult result);
        /// </code>
        /// </summary>
        public static bool TryDeserialize<T>(string text, out T value, out DataResult result, RonOptions options = null)
        {
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                result = TryDeserializeInto(text, Variant.From(target), options);
                value = result.IsOk() ? target : default;
                return result.IsOk();
            }
            result = TryDeserialize(text, TypeOf<T>(), options);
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
