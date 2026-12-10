using System;

namespace Godot
{
    public static partial class DataMapper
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
        /// Like <see cref="TryToValues(Variant, DataMapperOptions)"/>, with the values as an <c>out</c> parameter.
        /// Never prints.
        /// </summary>
        public static bool TryToValues(Variant value, out Variant values, out DataResult result, DataMapperOptions options = null)
        {
            result = TryToValues(value, options);
            values = result.GetValue();
            return result.IsOk();
        }

        /// <summary>
        /// Builds a <typeparamref name="T"/> from plain values. A collection such as
        /// <c>Godot.Collections.Array&lt;Item&gt;</c> builds the typed target and fills it.
        /// </summary>
        public static T FromValues<T>(Variant values, DataMapperOptions options = null)
        {
            return TryFromValues(values, out T value, out DataResult result, options) ? value : default;
        }

        /// <summary>
        /// Builds a <typeparamref name="T"/> from plain values and returns a <see cref="DataResult"/> with the error
        /// and its variable. Never prints.
        /// </summary>
        public static bool TryFromValues<T>(Variant values, out T value, out DataResult result, DataMapperOptions options = null)
        {
            if (IsCollection(typeof(T)))
            {
                T target = Activator.CreateInstance<T>();
                result = TryFromValuesInto(values, Variant.From(target), options);
                value = result.IsOk() ? target : default;
                return result.IsOk();
            }
            result = TryFromValues(values, TypeOf<T>(), options);
            if (!result.IsOk())
            {
                value = default;
                return false;
            }
            value = result.GetValue().As<T>();
            return true;
        }

        /// <summary>
        /// Fills a typed array, a typed dictionary or an object in place. Returns a <see cref="DataResult"/> and never prints.
        /// </summary>
        public static bool TryFromValuesInto(Variant values, Variant target, out DataResult result, DataMapperOptions options = null)
        {
            result = TryFromValuesInto(values, target, options);
            return result.IsOk();
        }

        /// <summary>
        /// Registers the rules of the class <typeparamref name="T"/> as a pair.
        /// </summary>
        public static Error RegisterConverter<T>(Func<T, Variant> toValues, Func<Variant, T> fromValues) where T : GodotObject
        {
            return RegisterConverter(typeof(T).Name,
                Callable.From((GodotObject obj) => toValues((T)obj)),
                Callable.From((Variant values) => Variant.From(fromValues(values))));
        }

        /// <summary>
        /// Returns <see langword="true"/> if a converter applies to <typeparamref name="T"/> (a converter of a parent class counts).
        /// </summary>
        public static bool HasConverter<T>() where T : GodotObject
        {
            return HasConverter(typeof(T).Name);
        }
    }
}
