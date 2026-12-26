using System;
using System.Diagnostics;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Godot.NativeInterop;

#nullable enable

namespace Godot.Bridge;

public static partial class ScriptManagerBridge
{
    // Only the tests of the script itself, its base script lists its own.
    private const BindingFlags TestMethodFlags =
        BindingFlags.DeclaredOnly | BindingFlags.Instance | BindingFlags.Static |
        BindingFlags.NonPublic | BindingFlags.Public;

    [UnmanagedCallersOnly]
    internal static unsafe void GetTestList(IntPtr scriptPtr, godot_array* outTests)
    {
        try
        {
            Type scriptType = _scriptTypeBiMap.GetScriptType(scriptPtr);

            using var tests = new Collections.Array();

            // Reflection promises no order, the metadata tokens follow the order in the file.
            foreach (var method in scriptType.GetMethods(TestMethodFlags).OrderBy(m => m.MetadataToken))
            {
                var testAttr = method.GetCustomAttribute<TestAttribute>(inherit: false);

                if (testAttr == null)
                    continue;

                tests.Add(new Collections.Dictionary()
                {
                    { "function", method.Name },
                    { "name", testAttr.Name.Length > 0 ? testAttr.Name : method.Name },
                    { "is_static", method.IsStatic }
                });
            }

            *outTests = NativeFuncs.godotsharp_array_new_copy((godot_array)tests.NativeValue);
        }
        catch (Exception e)
        {
            ExceptionUtils.LogException(e);
            *outTests = NativeFuncs.godotsharp_array_new();
        }
    }

    /// <summary>
    /// Calls a test. If <paramref name="refCallError"/> stays OK, <paramref name="finishFunc"/> is called exactly once,
    /// possibly before this method returns.
    /// </summary>
    [UnmanagedCallersOnly]
    internal static unsafe void CallTest(IntPtr scriptPtr, IntPtr godotObjectGCHandle, godot_string* function,
        ulong stateId,
        delegate* unmanaged<ulong, godot_variant*, godot_string*, godot_string*, godot_string*, godot_string*, int, void> finishFunc,
        godot_variant_call_error* refCallError)
    {
        try
        {
            Type scriptType = _scriptTypeBiMap.GetScriptType(scriptPtr);

            var test = scriptType.GetMethod(Marshaling.ConvertStringToManaged(*function),
                TestMethodFlags, Type.EmptyTypes);

            if (test == null)
            {
                (*refCallError).Error = godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INVALID_METHOD;
                return;
            }

            object? instance = null;

            if (!test.IsStatic)
            {
                if (godotObjectGCHandle != IntPtr.Zero)
                    instance = GCHandle.FromIntPtr(godotObjectGCHandle).Target;

                if (instance == null)
                {
                    (*refCallError).Error = godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INSTANCE_IS_NULL;
                    return;
                }
            }

            RunTest(test, instance, stateId, (IntPtr)finishFunc);
        }
        catch (Exception e)
        {
            ExceptionUtils.LogException(e);
            (*refCallError).Error = godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INVALID_METHOD;
        }
    }

    // A pointer cannot live across an `await`, so the function to call at the end comes as IntPtr.
    private static async void RunTest(System.Reflection.MethodInfo test, object? instance, ulong stateId,
        IntPtr finishFunc)
    {
        object? result;

        try
        {
            result = test.Invoke(instance, BindingFlags.DoNotWrapExceptions, binder: null, parameters: null,
                culture: null);

            if (result is Task<bool> boolTask)
                result = await boolTask;
            else if (result is Task<Error> errorTask)
                result = await errorTask;

            if (result is not (bool or Error))
            {
                throw new InvalidOperationException(
                    "A method with [Test] must return bool, Error, Task<bool> or Task<Error>.");
            }
        }
        catch (Exception e)
        {
            FinishTestWithException(e, stateId, finishFunc);
            return;
        }

        FinishTest(result, stateId, finishFunc);
    }

    private static unsafe void FinishTest(object result, ulong stateId, IntPtr finishFunc)
    {
        godot_variant value = result is bool passed ?
            VariantUtils.CreateFromBool(passed) :
            VariantUtils.CreateFromInt((long)(Error)result);

        ((delegate* unmanaged<ulong, godot_variant*, godot_string*, godot_string*, godot_string*, godot_string*, int, void>)
            finishFunc)(stateId, &value, null, null, null, null, 0);
    }

    private static unsafe void FinishTestWithException(Exception e, ulong stateId, IntPtr finishFunc)
    {
        string func = "";
        string file = "";
        int line = 0;

        // The first line in the code of the project, not the one inside a library that threw.
        foreach (StackFrame frame in new StackTrace(e, fNeedFileInfo: true).GetFrames())
        {
            string? frameFile = frame.GetFileName();

            if (string.IsNullOrEmpty(frameFile) ||
                frame.GetMethod()?.Module.Assembly == typeof(ScriptManagerBridge).Assembly)
            {
                continue;
            }

            DebuggingUtils.GetStackFrameMethodDecl(frame, out func);
            file = frameFile;
            line = frame.GetFileLineNumber();
            break;
        }

        godot_variant value = default;
        using godot_string nType = Marshaling.ConvertStringToNative(e.GetType().FullName);
        using godot_string nMessage = Marshaling.ConvertStringToNative(e.Message);
        using godot_string nFunc = Marshaling.ConvertStringToNative(func);
        using godot_string nFile = Marshaling.ConvertStringToNative(file);

        ((delegate* unmanaged<ulong, godot_variant*, godot_string*, godot_string*, godot_string*, godot_string*, int, void>)
            finishFunc)(stateId, &value, &nType, &nMessage, &nFunc, &nFile, line);
    }
}
