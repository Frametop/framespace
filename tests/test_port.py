#!/usr/bin/env python3
"""The port tool (tools/port.py), without building anything: reading an Xcode project's file,
finding an app's Swift files and what goes in its bundle (files the project lists, and folders
Xcode 16 keeps in step with the disk), what a copy of a Swift file changes, the Swift package it
writes, and reading a compiler's errors as what the SDK lacks. The projects here are made up for
the test.
Run: python3 tests/test_port.py"""
import json
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'tools'))
from porting import diagnose, package, pbx, report, sources, xcode  # noqa: E402

# An app as Xcode 15 writes one: every file listed, in groups, with a package beside it.
LISTED = textwrap.dedent('''\
    // !$*UTF8*$!
    {
        archiveVersion = 1;
        objectVersion = 56;
        objects = {
            F1 /* App.swift */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.swift; path = App.swift; sourceTree = "<group>"; };
            F2 = {isa = PBXFileReference; path = "Big View.swift"; sourceTree = "<group>"; };
            F3 = {isa = PBXFileReference; lastKnownFileType = folder.assetcatalog; path = Assets.xcassets; sourceTree = "<group>"; };
            F4 = {isa = PBXFileReference; path = Shader.metal; sourceTree = "<group>"; };
            F5 = {isa = PBXFileReference; path = "Preview Assets.xcassets"; sourceTree = "<group>"; };
            F6 = {isa = PBXFileReference; lastKnownFileType = wrapper; path = Stuff; sourceTree = "<group>"; };
            F7 = {isa = PBXFileReference; path = Lost.swift; sourceTree = "<group>"; };
            F8 = {isa = PBXFileReference; path = System/Library/Frameworks/AVKit.framework; sourceTree = SDKROOT; };
            B1 = {isa = PBXBuildFile; fileRef = F1; };
            B2 = {isa = PBXBuildFile; fileRef = F2; };
            B3 = {isa = PBXBuildFile; fileRef = F3; };
            B4 = {isa = PBXBuildFile; fileRef = F4; };
            B5 = {isa = PBXBuildFile; fileRef = F5; };
            B6 = {isa = PBXBuildFile; productRef = D1; };
            B7 = {isa = PBXBuildFile; fileRef = F7; };
            B8 = {isa = PBXBuildFile; fileRef = F8; };
            G0 = {isa = PBXGroup; children = (G1, G3, ); sourceTree = "<group>"; };
            G1 = {isa = PBXGroup; children = (F1, G2, F3, F4, G4, F7, ); path = Thing; sourceTree = "<group>"; };
            G2 = {isa = PBXGroup; children = (F2, ); path = Views; sourceTree = "<group>"; };
            G3 = {isa = PBXGroup; children = (F6, ); path = Packages; sourceTree = "<group>"; };
            G4 = {isa = PBXGroup; children = (F5, ); path = "Preview Content"; sourceTree = "<group>"; };
            S1 = {isa = PBXSourcesBuildPhase; files = (B1, B2, B4, B7, ); };
            S2 = {isa = PBXResourcesBuildPhase; files = (B3, B5, ); };
            S3 = {isa = PBXFrameworksBuildPhase; files = (B6, B8, ); };
            D1 = {isa = XCSwiftPackageProductDependency; productName = Stuff; };
            D2 = {isa = XCSwiftPackageProductDependency; package = R1; productName = Confetti; };
            R1 = {isa = XCRemoteSwiftPackageReference; repositoryURL = "https://example.com/someone/Confetti.git";
                requirement = {kind = upToNextMajorVersion; minimumVersion = 1.2.0; }; };
            C1 = {isa = XCBuildConfiguration; name = Debug; buildSettings = {SDKROOT = xros; SWIFT_VERSION = 5.0; }; };
            C2 = {isa = XCBuildConfiguration; name = Release; buildSettings = {SDKROOT = xros; SWIFT_VERSION = 5.0; }; };
            C3 = {isa = XCBuildConfiguration; name = Release; buildSettings = {
                DEVELOPMENT_ASSET_PATHS = "\\"Thing/Preview Content\\"";
                INFOPLIST_KEY_NSHandsTrackingUsageDescription = "To play";
                PRODUCT_NAME = "$(TARGET_NAME)"; SUPPORTED_PLATFORMS = "xros xrsimulator"; TARGETED_DEVICE_FAMILY = "1,2,7"; }; };
            L1 = {isa = XCConfigurationList; buildConfigurations = (C1, C2, ); };
            L2 = {isa = XCConfigurationList; buildConfigurations = (C3, ); };
            T1 = {isa = PBXNativeTarget; name = "My Thing"; productType = "com.apple.product-type.application";
                buildConfigurationList = L2; buildPhases = (S1, S2, S3, ); packageProductDependencies = (D1, D2, ); };
            T2 = {isa = PBXNativeTarget; name = Tests; productType = "com.apple.product-type.bundle.unit-test"; buildPhases = (); };
            P1 = {isa = PBXProject; buildConfigurationList = L1; mainGroup = G0; projectDirPath = ""; targets = (T1, T2, ); };
        };
        rootObject = P1 /* Project object */;
    }
    ''')

# An app as Xcode 16 writes one: a folder that is the target's, but for what's taken out.
FOLDER = textwrap.dedent('''\
    // !$*UTF8*$!
    {
        objectVersion = 77;
        objects = {
            E1 = {isa = PBXFileSystemSynchronizedBuildFileExceptionSet; membershipExceptions = (Info.plist, Notes/Draft.swift, ); target = T1; };
            Y1 = {isa = PBXFileSystemSynchronizedRootGroup; exceptions = (E1, ); path = Kept; sourceTree = "<group>"; };
            G0 = {isa = PBXGroup; children = (Y1, ); sourceTree = "<group>"; };
            C1 = {isa = XCBuildConfiguration; name = Release; buildSettings = {SDKROOT = xros; SWIFT_VERSION = 6.0; XROS_DEPLOYMENT_TARGET = 2.0; }; };
            L1 = {isa = XCConfigurationList; buildConfigurations = (C1, ); };
            T1 = {isa = PBXNativeTarget; name = Kept; productType = "com.apple.product-type.application";
                buildConfigurationList = L1; buildPhases = (); fileSystemSynchronizedGroups = (Y1, ); };
            P1 = {isa = PBXProject; buildConfigurationList = L1; mainGroup = G0; targets = (T1, ); };
        };
        rootObject = P1;
    }
    ''')

APP = textwrap.dedent('''\
    import SwiftUI
    import RealityKit
    import Stuff
    import AVKit
    @preconcurrency import Combine

    @main struct ThingApp: App {
        var body: some Scene { WindowGroup { BigView() } }
    }
    #if os(visionOS)
    let where_ = "a Vision Pro"   // not os(visionOS) in "os(visionOS)"
    #endif
    ''')

VIEW = textwrap.dedent('''\
    import SwiftUI

    struct BigView: View {
        var body: some View { Text("a } brace") }
    }

    #Preview("Big", traits: .fixedLayout(width: 100, height: 100)) {
        BigView()
            .padding("}".count)
    }

    #Preview {
        BigView()
    }
    final class Model {}
    ''')


def write(root, files):
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)


class PortTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name).resolve()

    def listed(self):
        root = self.tmp / 'listed'
        write(root, {
            'Thing.xcodeproj/project.pbxproj': LISTED,
            'Thing/App.swift': APP, 'Thing/Views/Big View.swift': VIEW, 'Thing/Shader.metal': '',
            'Thing/Assets.xcassets/Contents.json': '{}', 'Thing/Preview Content/Preview Assets.xcassets/Contents.json': '{}',
            'Packages/Stuff/Package.swift': '', 'Packages/Stuff/Sources/Stuff/Stuff.swift': 'import Foundation\npublic let stuff = Bundle.module\n',
            'Packages/Stuff/Sources/Stuff/Stuff.rkassets/Scene.usda': '', 'Packages/Stuff/Package.realitycomposerpro/x.json': '{}',
        })
        return xcode.read(root)

    def test_a_project_file_reads(self):
        got = pbx.loads('// !$*UTF8*$!\n{ a = 1; "b c" = ( x, "y\\"z", /* note */ ); d = { e = "\\U00e9\\n"; }; f = <0aff>; }\n')
        self.assertEqual(got, {'a': '1', 'b c': ['x', 'y"z'], 'd': {'e': 'é\n'}, 'f': b'\x0a\xff'})
        with self.assertRaises(pbx.PbxError):
            pbx.loads('{ a = "never closed; }')
        with self.assertRaises(pbx.PbxError):
            pbx.loads('{ a = 1 }')

    def test_a_listed_projects_app(self):
        project = self.listed()
        self.assertEqual([t.name for t in project.targets], ['My Thing', 'Tests'])
        t = project.app()
        self.assertEqual((t.name, t.module, t.platforms), ('My Thing', 'My_Thing', ['visionOS']))
        self.assertEqual([p.relative_to(project.root).as_posix() for p in t.sources], ['Thing/App.swift', 'Thing/Views/Big View.swift'])
        self.assertEqual([p.name for p in t.resources], ['Assets.xcassets'], "not the previews' own")
        self.assertEqual([p.name for p in t.other_code], ['Shader.metal'])
        self.assertEqual([p.name for p in t.gone], ['Lost.swift'])
        self.assertEqual(t.frameworks, ['AVKit'])
        (stuff, beside), (confetti, fetched) = t.products
        self.assertEqual((stuff, beside.path), ('Stuff', project.root / 'Packages/Stuff'))
        self.assertEqual((confetti, fetched.url, fetched.wants), ('Confetti', 'https://example.com/someone/Confetti.git', 'kind upToNextMajorVersion minimumVersion 1.2.0'))
        self.assertEqual(t.info, {'NSHandsTrackingUsageDescription': 'To play'})
        self.assertEqual(t.settings['SWIFT_VERSION'], '5.0', "the project's settings under the target's")
        with self.assertRaises(SystemExit):
            project.app('Nope')

    def test_virtual_group_points_to_sibling_models(self):
        root = self.listed().root
        write(root, {'Thing.xcodeproj/project.pbxproj': LISTED.replace('path = Assets.xcassets;', 'path = Virtual/../../../Models/Body.usdc;'),
                     '../Models/Body.usdc': 'model'})
        project = xcode.read(root)
        self.assertEqual(project.app().resources, [self.tmp / 'Models/Body.usdc'])
        for full in (True, False):
            out = self.tmp / 'out'
            made = package.make(project, project.app(), out, resources=full)
            self.assertEqual(bool(list(out.rglob('Body.usdc'))), full)
            data = report.as_json(made, [], True)
            self.assertEqual(data['sources_only'], not full)
            self.assertIn(str(self.tmp / 'Models/Body.usdc'), data['resources'])

    def test_a_folder_the_project_keeps_in_step(self):
        root = self.tmp / 'folder'
        write(root, {
            'Kept.xcodeproj/project.pbxproj': FOLDER,
            'Kept/KeptApp.swift': 'import SwiftUI\n', 'Kept/Deep/Down/View.swift': '', 'Kept/Notes/Draft.swift': '', 'Kept/Info.plist': '',
            'Kept/Assets.xcassets/Contents.json': '{}', 'Kept/Ball.usdz': '', 'Kept/Kept.entitlements': '', 'Kept/.hidden': '',
            'Kept/Packages/Content/Package.swift': '', 'Kept/Packages/Content/Sources/Content/Content.swift': '',
        })
        t = xcode.read(root / 'Kept.xcodeproj').app()
        self.assertEqual([p.relative_to(root).as_posix() for p in t.sources], ['Kept/Deep/Down/View.swift', 'Kept/KeptApp.swift'])
        self.assertEqual([p.name for p in t.resources], ['Assets.xcassets', 'Ball.usdz'])
        self.assertEqual(t.platforms, ['visionOS'])

    def test_what_a_copy_changes(self):
        text, previews, asked = sources.port(VIEW)
        self.assertEqual(previews, 2)
        self.assertNotIn('#Preview', text)
        self.assertTrue(text.rstrip().endswith('final class Model {}'), 'what follows a preview stays')
        self.assertIn('Text("a } brace")', text)
        text, previews, asked = sources.port(APP)
        self.assertEqual((previews, asked), (0, 1))
        self.assertIn('#if os(Linux)\n', text)
        self.assertIn('// not os(visionOS) in "os(visionOS)"', text, 'comments and strings are left as they are')
        self.assertEqual(sources.imports(APP), {'SwiftUI', 'RealityKit', 'Stuff', 'AVKit', 'Combine'})
        self.assertEqual(sources.imports('// import Nope\nlet s = "import No"\nimport struct Foundation.URL\n'), {'Foundation'})
        self.assertEqual(sources.declared(VIEW), {'BigView': 'View', 'Model': ''})
        self.assertEqual(sources.declared('struct Box<T: Hashable>: Shape {}\nimport struct A.B\n'), {'Box': 'Shape'})
        self.assertTrue(sources.loads_urls('let r = URLRequest(url: u)'))
        self.assertFalse(sources.loads_urls('let u = URL(string: "URLSession")  // URLRequest'))
        self.assertEqual(sources.port('#Preview {\n    never closed\n')[1], 0, 'one it cannot find the end of stays')

    def test_the_package_it_writes(self):
        project = self.listed()
        out = self.tmp / 'out'
        made = package.make(project, project.app(), out)
        self.assertEqual(made.stand_ins, {'AVKit': 1}, 'the SDK has SwiftUI, RealityKit and Combine, and Stuff is beside it')
        self.assertEqual((made.previews, made.asked_vision), (2, 1))
        self.assertEqual(made.fetched, [('Confetti', 'https://example.com/someone/Confetti.git', 'kind upToNextMajorVersion minimumVersion 1.2.0')])
        self.assertEqual(made.other_code, ['Thing/Shader.metal'])
        self.assertEqual(made.files['Sources/My_Thing/Views/Big View.swift'], str(project.root / 'Thing/Views/Big View.swift'))
        self.assertTrue((out / 'Sources/My_Thing/Assets.xcassets/Contents.json').exists())
        self.assertTrue((out / 'Sources/Stuff/Stuff.rkassets/Scene.usda').exists())
        self.assertFalse((out / 'Sources/My_Thing/Preview Content').exists())
        self.assertIn('stands in', (out / 'Stubs/AVKit/AVKit.swift').read_text())
        manifest = (out / 'Package.swift').read_text()
        self.assertNotIn('Stubs/Combine', manifest)
        for line in ('.target(name: "AVKit", path: "Stubs/AVKit"),',
                     'name: "Stuff", dependencies: [] + sdk + standIns, path: "Sources/Stuff",',
                     'resources: [.copy("Stuff.rkassets")],',
                     'let asFoundation: [SwiftSetting] = [.unsafeFlags(["-Xfrontend", "-import-module", "-Xfrontend", "Combine", "-Xfrontend", "-import-module", "-Xfrontend", "Observation"])]',
                     'swiftSettings: asFoundation),',
                     'name: "My_Thing", dependencies: ["Stuff"] + sdk + standIns, path: "Sources/My_Thing",',
                     'resources: [.copy("Assets.xcassets")],',
                     'swiftLanguageModes: [.v5]'):
            self.assertIn(line, manifest)
        self.assertIn('.package(path: "', manifest)
        self.assertEqual(package.Made.load(out).stand_ins, made.stand_ins)
        self.assertEqual((project.root / 'Thing/Views/Big View.swift').read_text(), VIEW, "the app's own file is as it was")

        # again over its own folder is fine; over someone else's is not
        package.make(project, project.app(), out, resources=False)
        self.assertFalse((out / 'Sources/My_Thing/Assets.xcassets').exists())
        self.assertIn('resources: [.copy("left-behind.txt")]', (out / 'Package.swift').read_text(), 'a target that had a bundle still has one')
        self.assertTrue((out / 'Sources/Stuff/left-behind.txt').exists())
        other = self.tmp / 'mine'
        write(other, {'keep.txt': ''})
        with self.assertRaises(SystemExit):
            package.make(project, project.app(), other)
        self.assertTrue((other / 'keep.txt').exists())

    def test_what_a_builds_errors_say(self):
        project = self.listed()
        out = REPO / 'build/port/test-port'   # (the compiler names files as the container has them: under the repo)
        self.addCleanup(lambda: __import__('shutil').rmtree(out, ignore_errors=True))
        made = package.make(project, project.app(), out, resources=False)
        seen = '/src/build/port/test-port/Sources/My_Thing'
        output = textwrap.dedent(f'''\
            {seen}/App.swift:4:8: error: no such module 'AVKit'
            {seen}/App.swift:8:44: error: cannot find 'VideoPlayer' in scope
            {seen}/Views/Big View.swift:4:40: error: cannot find 'VideoPlayer' in scope
            {seen}/Views/Big View.swift:4:40: error: cannot find 'VideoPlayer' in scope
            {seen}/App.swift:8:10: error: cannot find type 'AVPlayer' in scope
            {seen}/App.swift:8:20: error: value of type 'some View' has no member 'glassBackgroundEffect'
            {seen}/App.swift:8:21: error: value of type 'Binding<Bool>' has no member 'animation'
            {seen}/App.swift:8:22: error: type 'ShapeStyle' has no member 'regularMaterial'
            {seen}/App.swift:8:23: error: cannot infer contextual base in reference to member 'plain'
            {seen}/App.swift:8:24: error: unknown attribute 'Query'
            {seen}/App.swift:8:25: error: value of type 'BigView' has no member 'thing'
            {seen}/App.swift:8:26: error: cannot find 'Model' in scope
            {seen}/App.swift:8:32: error: extra argument 'spacing' in call
            {seen}/App.swift:8:5: error: no exact matches in call to instance method 'onChange'
            {seen}/App.swift:9:1: error: expected '}}' in struct
            /src/sdk/Sources/SwiftUI/View.swift:1:1: error: not the app's
            {seen}/App.swift:8:1: warning: unused
            ''')
        found = {(f.kind, f.name): f for f in diagnose.read(output, made)}
        self.assertEqual(sorted(k for k in found if k[0] != 'other'), [
            ('attribute', '@Query'), ('call', 'WindowGroup()'), ('call', 'onChange'),
            ('member', '.plain'), ('member', 'Binding.animation'), ('member', 'ShapeStyle.regularMaterial'), ('member', 'View.glassBackgroundEffect'),
            ('member', 'View.thing'),
            ('module', 'AVKit'), ('name', 'AVPlayer'), ('name', 'VideoPlayer')])
        player = found[('name', 'VideoPlayer')]
        self.assertEqual(player.places, [(str(project.root / 'Thing/App.swift'), 8), (str(project.root / 'Thing/Views/Big View.swift'), 4)],
                         "in the app's own files, each place once")
        others = sorted(f.name for f in found.values() if f.kind == 'other')
        self.assertEqual(others, ["cannot find 'Model' in scope", "expected '}' in struct"], "one of the app's own follows from something else")
        self.assertIn(('member', 'View.thing'), found, "a member the app's own BigView lacks is one a View has at Apple's")
        self.assertEqual(diagnose.read(output, made)[0].name, 'VideoPlayer', 'the most places first')

        text = '\n'.join(report.after_building(made, list(found.values()), False))
        self.assertIn('VideoPlayer  [Thing/App.swift:8 and 1 more]', text)
        self.assertIn("Modules the Frame has no module for:\n    AVKit", text)
        self.assertIn('release bundle and behavior untested', ' '.join(report.after_building(made, [], True)))
        self.assertEqual(len(report.as_json(made, [player], False)['findings'][0]['locations']), 2)

    def test_counting_over_apps(self):
        def app(name, built, *findings):
            return {'app': name, 'built': built, 'findings': [{'kind': k, 'name': n, 'places': p, 'said': ''} for k, n, p in findings]}
        reports = [app('A', False, ('name', 'VideoPlayer', 3), ('member', 'View.ornament', 1), ('other', 'x', 9)),
                   app('B', False, ('name', 'VideoPlayer', 1)), app('C', True)]
        self.assertEqual(report.count(reports), [('name', 'VideoPlayer', 2, 4), ('member', 'View.ornament', 1, 1)])
        text = report.counted(reports)
        self.assertIn('3 apps, 1 passed a debug build (C).', text)
        self.assertIn('| `VideoPlayer` | name | 2 | 4 |', text)

    def test_what_it_says_before_building(self):
        project = self.listed()
        t = project.app()
        made = package.make(project, t, self.tmp / 'out', resources=False)
        text = '\n'.join(report.before_building(made, t))
        for part in ('My Thing: 2 Swift files (visionOS)', 'package beside it: Stuff', 'package it fetches: Confetti from https://example.com/someone/Confetti.git',
                     "1 files the project names aren't there: Thing/Lost.swift", "1 files Xcode compiles that aren't Swift, left out: Thing/Shader.metal",
                     'AVKit (1 files)', '2 #Preview blocks taken out', '1 places ask os(visionOS)'):
            self.assertIn(part, text)
        json.dumps(report.as_json(made, [], True))


if __name__ == '__main__':
    unittest.main()
