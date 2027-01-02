#include "stpch.h"
#include "Recipe.h"

// Every number of the parts: its name, its limits and what it does. The panel, the file and the variations read this table

namespace Lunex::Nature {

	namespace {
		constexpr uint32_t Bit(Kind k) { return 1u << static_cast<int>(k); }
		constexpr uint32_t S = Bit(Kind::Stem), L = Bit(Kind::Leaf), B = Bit(Kind::Body), T = Bit(Kind::Plate), R = Bit(Kind::Rock), C = Bit(Kind::Crystal), M = Bit(Kind::Model), K = Bit(Kind::Lichen);
		constexpr uint32_t Look = S | L | B | T | R | C, All = Look | M;

		constexpr const char* kPlaces[] = { "On the ground", "Along it", "At its tip", "On its surface" };
		constexpr const char* kArrange[] = { "Spiral", "Two rows", "By chance" };
		constexpr const char* kEnds[] = { "Point", "Round", "Sawn", "Broken" };
		constexpr const char* kOutlines[] = { "Strip", "Oval", "Lance", "Drop", "Heart", "Disc", "Fan", "Needle", "Lobed", "Hand", "Petal", "Spoon", "Elliptic" };
		constexpr const char* kForms[] = { "Ball", "Drawn", "Cap", "Cup", "Shelf" };
		constexpr const char* kRocks[] = { "Boulder", "Pebble", "Shard", "Slab", "Cliff", "Column", "Spire" };
		constexpr const char* kHabits[] = { "Quartz", "Double ended", "Blade", "Cube", "Octahedron", "Splinter" };
		constexpr const char* kPatterns[] = { "Bark", "Smooth bark", "Wood", "Leaf", "Petal", "Flesh", "Stone", "Layers", "Crystal", "Ore", "Needles", "Bands", "Lichen" };
		constexpr const char* kLichens[] = { "Rosette", "Crust", "Tuft" };
		constexpr const char* kCrowns[] = { "None", "Dome", "Sphere", "Cone", "Column", "Vase", "Umbrella" };
		constexpr const char* kGlowAt[] = { "Everywhere", "Tips", "Veins", "Spots", "Edges" };

		constexpr const char* kMeters = "%.3f m";
		constexpr const char* kDegrees = "%.0f\xC2\xB0";

		const ParamInfo kTable[] = {
			{ P::Place, "Place", "Grows", "Place", "Where its pieces go", 0, 3, 0, All, "%.0f", kPlaces, true },
			{ P::Amount, "Amount", "Amount", "Place", "Pieces on each thing it grows on (fewer on the short ones)", 1, 400, 1, All, "%.0f", {}, true },
			{ P::Group, "Group", "Together", "Place", "Pieces that come out at the same height: 2 are opposite, more make a whorl", 1, 60, 1, All, "%.0f", {}, true },
			{ P::Arrange, "Arrange", "Order", "Place", "How they turn around what they grow on", 0, 2, 0, All, "%.0f", kArrange, true },
			{ P::Turn, "Turn", "Turn", "Place", "From one piece to the next. 137.5 is the angle of nature: none covers another", 0, 360, 137.5f, All, "%.1f\xC2\xB0" },
			{ P::From, "From", "From", "Place", "Where they begin along what they grow on: 0 its base, 1 its tip", 0, 1, 0, All },
			{ P::To, "To", "To", "Place", "Where they end", 0, 1, 1, All },
			{ P::Area, "Area", "Spread", "Place", "Radius of the ground they take", 0, 20, 0, All, "%.2f m" },
			{ P::FacingUp, "FacingUp", "Facing up", "Place", "On a surface: 1 only where it looks at the sky (moss), -1 anywhere", -1, 1, -1, All },
			{ P::Angle, "Angle", "Angle", "Place", "How far it opens at the base of what it grows on. 0 follows it, 90 comes straight out", 0, 180, 45, All, kDegrees },
			{ P::AngleEnd, "AngleEnd", "Angle at the tip", "Place", "How far it opens at the tip", 0, 180, 45, All, kDegrees },
			{ P::AngleVary, "AngleVary", "Disorder", "Place", "Up to how much each piece leaves its angle", 0, 90, 8, All, kDegrees },
			{ P::SizeVary, "SizeVary", "Variety", "Place", "How different they are from one another", 0, 1, 0.15f, All | K },
			{ P::Sink, "Sink", "Sunk", "Place", "How much of it is inside what it grows on", 0, 1, 0, B | T | R | C | S | M },

			{ P::Shade, "Shade", "Fight for light", "Place", "Those that others cover do not grow: bare inside, full where the light is", 0, 1, 0, S | L },
			{ P::Browse, "Browse", "Browsed up to", "Place", "Nothing of it grows under this height: the flat underside of a tree that cattle eat", 0, 10, 0, S | L, "%.2f m" },

			{ P::Crown, "Crown", "Crown shape", "Crown", "On a stem of the ground: all that grows on it is trimmed into this shape. None: as it grows", 0, 6, 0, S, "%.0f", kCrowns, true },
			{ P::CrownWidth, "CrownWidth", "Width", "Crown", "From one side of the crown to the other", 0.05f, 100, 6, S, "%.2f m" },
			{ P::CrownHeight, "CrownHeight", "Height", "Crown", "From its lowest leaves to its top", 0.05f, 100, 4, S, "%.2f m" },
			{ P::CrownBase, "CrownBase", "Starts at", "Crown", "Height of its lowest leaves", 0, 60, 2, S, "%.2f m" },
			{ P::CrownFill, "CrownFill", "Inner leaves", "Crown", "How much grows deep inside, where the light does not get: 0 a shell, 1 as full as outside", 0, 1, 0.35f, S },
			{ P::CrownRough, "CrownRough", "Uneven edge", "Crown", "0 a clipped hedge, 1 ragged", 0, 1, 0.25f, S },

			{ P::Length, "Length", "Length", "Shape", "How long it is. A stem on another stem: times the length of that one. A model: its height, whatever it had", 0.001f, 100, 1, All, "%.3f" },
			{ P::Radius, "Radius", "Radius", "Shape", "At its base. A stem on another stem: times the radius that one has there", 0.0002f, 10, 0.05f, S | C | T, "%.4f" },
			{ P::Width, "Width", "Width", "Shape", "Across. A leaf: times its length", 0.002f, 60, 0.5f, L | B | T | R, "%.3f" },
			{ P::Depth, "Depth", "Depth", "Shape", "From front to back", 0.01f, 60, 1, R, kMeters },
			{ P::Thick, "Thick", "Thickness", "Shape", "0 is a sheet; more, a fleshy leaf or a plate", 0, 1, 0, L | T | B },

			{ P::TipRadius, "TipRadius", "At the tip", "Shape", "What is left of the radius at the tip", 0, 1, 0.1f, S },
			{ P::Flare, "Flare", "Foot", "Shape", "How much wider it gets where it is born", 0, 3, 0, S },
			{ P::FlareHeight, "FlareHeight", "Foot height", "Shape", "Times its radius", 0.2f, 12, 2, S },
			{ P::Bend, "Bend", "Bend", "Shape", "An even bend from the base to the tip", -360, 360, 0, S, kDegrees },
			{ P::Wander, "Wander", "Crooked", "Shape", "How much it loses its way", 0, 180, 15, S, kDegrees },
			{ P::WanderSize, "WanderSize", "Crooks", "Shape", "How many times it changes its mind", 0.5f, 12, 2.5f, S },
			{ P::Light, "Light", "To the light", "Shape", "It turns to the sky as it grows (or away from it: weeping)", -1, 1, 0, S },
			{ P::Weight, "Weight", "Weight", "Shape", "It gives way under its weight, more the longer it is", 0, 1, 0, S | L },
			{ P::Creep, "Creep", "Crawls", "Shape", "0 ignores the ground. A little: it does not go through it. 1: it crawls along it, like a root or ivy", 0, 1, 0, S },
			{ P::Curl, "Curl", "Curl", "Shape", "A roll at the tip: the head of a young fern, a tentacle", -1080, 1080, 0, S | L | T, kDegrees },
			{ P::Coil, "Coil", "Coil", "Shape", "Turns of a corkscrew", -12, 12, 0, S, "%.1f" },
			{ P::CoilWidth, "CoilWidth", "Coil width", "Shape", "How far the corkscrew opens", 0, 80, 25, S, kDegrees },
			{ P::Forks, "Forks", "Forks", "Shape", "Times it splits in two", 0, 5, 0, S, "%.0f", {}, true },
			{ P::ForkAngle, "ForkAngle", "Fork angle", "Shape", "Between the two arms", 5, 120, 40, S, kDegrees },
			{ P::End, "End", "End", "Shape", "How it finishes", 0, 3, 0, S, "%.0f", kEnds, true },
			{ P::Hollow, "Hollow", "Hollow", "Shape", "Empty inside, seen from its cut end", 0, 0.95f, 0, S },
			{ P::Tunnel, "Tunnel", "How deep", "Shape", "How far the hollow goes: 0 a hole at its end, 1 from one end to the other", 0, 1, 0, S },
			{ P::Splinters, "Splinters", "Splinters", "Shape", "How uneven a broken end is, times its radius", 0, 6, 0, S },
			{ P::Twist, "Twist", "Twisted grain", "Shape", "Turns that its fibres give from the base to the tip", -3, 3, 0, S },

			{ P::Knots, "Knots", "Knots", "Wood", "Scars of the branches it lost; the grain goes around them", 0, 80, 0, S, "%.0f", {}, true },
			{ P::KnotSize, "KnotSize", "Knot size", "Wood", "Times its radius", 0.05f, 1.2f, 0.3f, S },
			{ P::KnotHoles, "KnotHoles", "Rotten knots", "Wood", "How many of them are holes", 0, 1, 0.25f, S },
			{ P::Splits, "Splits", "Splits", "Wood", "Cracks along it, from drying", 0, 24, 0, S, "%.0f", {}, true },
			{ P::SplitDepth, "SplitDepth", "Split depth", "Wood", "", 0, 1, 0.5f, S },
			{ P::Bare, "Bare", "Without bark", "Wood", "How much of its bark fell off", 0, 1, 0, S },
			{ P::Open, "Open", "Open wall", "Wood", "Its wall is gone and the hollow is seen: a crevice, a cave at its foot, half a trunk. It needs Hollow", 0, 1, 0, S },
			{ P::OpenAt, "OpenAt", "Opening at", "Wood", "Where along it", 0, 1, 0.5f, S },
			{ P::OpenLength, "OpenLength", "Opening length", "Wood", "Of its length", 0.03f, 2, 0.4f, S },

			{ P::Ridges, "Ridges", "Ridges", "Relief", "Folds along it: a fluted trunk, buttress roots, a cactus", 0, 40, 0, S, "%.0f", {}, true },
			{ P::RidgeDepth, "RidgeDepth", "Ridge depth", "Relief", "", 0, 1, 0.2f, S },
			{ P::RidgeRise, "RidgeRise", "Ridge height", "Relief", "Up to where they go", 0.02f, 1, 1, S },
			{ P::Lumps, "Lumps", "Lumps", "Relief", "Bumps and hollows", 0, 1, 0, S | B },
			{ P::LumpSize, "LumpSize", "Lump size", "Relief", "Times its radius", 0.2f, 8, 2, S | B },
			{ P::Flat, "Flat", "Flattened", "Relief", "0 round, 1 a ribbon", 0, 0.98f, 0, S },

			{ P::Outline, "Outline", "Outline", "Shape", "The shape of the leaf", 0, 12, 1, L, "%.0f", kOutlines, true },
			{ P::Lobes, "Lobes", "Lobes", "Shape", "Of a lobed leaf, fingers of a hand, needles on each side", 1, 40, 5, L, "%.0f", {}, true },
			{ P::LobeDepth, "LobeDepth", "Lobe depth", "Shape", "", 0, 1, 0.5f, L },
			{ P::Stalk, "Stalk", "Stalk", "Shape", "The part of its length that is only stalk", 0, 0.7f, 0.08f, L },
			{ P::Fold, "Fold", "Fold", "Shape", "Closed along its middle like a book", -80, 80, 12, L, kDegrees },
			{ P::Cup, "Cup", "Cup", "Shape", "Its sides rise like a spoon", -1, 1, 0, L },
			{ P::Ruffle, "Ruffle", "Ruffled", "Shape", "Its edge waves", 0, 1, 0, L },
			{ P::Ruffles, "Ruffles", "Waves", "Shape", "How many", 1, 16, 4, L, "%.0f", {}, true },
			{ P::FaceLight, "FaceLight", "Faces the light", "Shape", "It turns its face to the sky", 0, 1, 0.4f, L },
			{ P::Round, "Round", "Soft crown", "Shape", "The light sees the whole crown as one round thing, not every leaf", 0, 1, 0.5f, L },

			{ P::Cross, "Cross", "Crossed", "Shape", "Sheets of the same leaf through each other: a flat twig of a photograph gets volume", 1, 4, 1, L, "%.0f", {}, true },

			{ P::Form, "Form", "Form", "Shape", "A ball, what the curve draws, a mushroom cap, an open cup, or a shelf that comes out of what it grows on", 0, 4, 0, B, "%.0f", kForms, true },
			{ P::Ribs, "Ribs", "Ribs", "Relief", "Folds from its base to its top", 0, 40, 0, B, "%.0f", {}, true },
			{ P::RibDepth, "RibDepth", "Rib depth", "Relief", "", 0, 1, 0.2f, B },

			{ P::Lift, "Lift", "Lifted", "Shape", "How far its loose end leaves the surface", 0, 120, 25, T, kDegrees },
			{ P::Ragged, "Ragged", "Ragged", "Shape", "How torn its edges are", 0, 1, 0.5f, T },

			{ P::RockForm, "RockForm", "Form", "Shape", "What it starts from", 0, 6, 0, R, "%.0f", kRocks, true },
			{ P::Fused, "Fused", "Masses", "Shape", "Stones grown into one: an outcrop, not an egg", 1, 8, 1, R, "%.0f", {}, true },
			{ P::Cuts, "Cuts", "Cuts", "Shape", "Flat faces where it broke", 0, 40, 12, R, "%.0f", {}, true },
			{ P::Edge, "Edge", "Worn edges", "Shape", "0 sharp, 1 rounded by water and wind", 0, 1, 0.2f, R },
			{ P::Flakes, "Flakes", "Broken in steps", "Relief", "Plates that came off and left ledges behind", 0, 1, 0, R },
			{ P::FlakeSize, "FlakeSize", "Step size", "Relief", "Times the rock", 0.05f, 1, 0.35f, R },
			{ P::Chips, "Chips", "Chipped edges", "Relief", "Bites out of its edges", 0, 1, 0, R },
			{ P::Tilt, "Tilt", "Leaning layers", "Relief", "Of the layers of the stone", -90, 90, 8, R, kDegrees },
			{ P::Rough, "Rough", "Rough", "Relief", "Bumps and hollows, large and small", 0, 1, 0.3f, R },
			{ P::RoughSize, "RoughSize", "Bump size", "Relief", "Of the largest ones, times the rock", 0.05f, 1.5f, 0.5f, R },
			{ P::Strata, "Strata", "Layers", "Relief", "Beds of harder and softer stone", 0, 40, 0, R, "%.0f", {}, true },
			{ P::StrataDepth, "StrataDepth", "Layer depth", "Relief", "How much the soft ones were eaten away", 0, 1, 0.4f, R },
			{ P::Cracks, "Cracks", "Cracks", "Relief", "Blocks from side to side between cracks", 0, 16, 0, R, "%.1f" },
			{ P::CrackDepth, "CrackDepth", "Crack depth", "Relief", "", 0, 1, 0.4f, R },
			{ P::Holes, "Holes", "Holes", "Relief", "Bubbles of lava, stone eaten by water", 0, 1, 0, R },
			{ P::HoleSize, "HoleSize", "Hole size", "Relief", "Times the rock", 0.02f, 0.6f, 0.12f, R },
			{ P::Erosion, "Erosion", "Runnels", "Relief", "Furrows that the rain opened from top to bottom", 0, 1, 0, R },
			{ P::Veins, "Veins", "Veins", "Veins", "Veins of something else in the stone, from side to side", 0, 10, 0, R, "%.1f" },
			{ P::VeinWidth, "VeinWidth", "Vein width", "Veins", "Times the rock", 0.002f, 0.12f, 0.02f, R, "%.3f" },
			{ P::VeinDepth, "VeinDepth", "Vein relief", "Veins", "Under 0 they are open cracks, over 0 they stand out", -1, 1, -0.4f, R },

			{ P::Habit, "Habit", "Form", "Shape", "How it grows", 0, 5, 0, C, "%.0f", kHabits, true },
			{ P::Sides, "Sides", "Sides", "Shape", "", 3, 12, 6, C, "%.0f", {}, true },
			{ P::TipLength, "TipLength", "Point", "Shape", "The part of it that is its point", 0, 0.9f, 0.22f, C },
			{ P::Uneven, "Uneven", "Uneven faces", "Shape", "No two faces grew the same", 0, 1, 0.35f, C },
			{ P::Steps, "Steps", "Growth lines", "Relief", "Lines across its sides", 0, 1, 0.3f, C },

			{ P::Tint, "Tint", "Its own colour", "Look", "Over a scan: 0 the photograph as it is, 1 the colours below with its light and dark", 0, 1, 0, Look },
			{ P::Pattern, "Pattern", "Surface", "Look", "What it is made of. Needles: a whole twig of a conifer cut out of one leaf. Bands: a ring for each season", 0, 12, 0, Look, "%.0f", kPatterns, true },
			{ P::PatternSize, "PatternSize", "Grain", "Look", "Size of its drawing", 0.05f, 10, 1, Look | K },
			{ P::Relief, "Relief", "Fine relief", "Look", "", 0, 3, 1, Look | K },
			{ P::Roughness, "Roughness", "Roughness", "Look", "0 a mirror, 1 dull", 0, 1, 0.8f, Look | K },
			{ P::Silk, "Silk", "Silky", "Look", "Its shine goes across it in bands, as on hair or satin", 0, 1, 0, Look },
			{ P::Translucent, "Translucent", "Lets light through", "Look", "A leaf against the sun; the inside of a crystal", 0, 1, 0, Look },
			{ P::Growth, "Growth", "Moss or snow", "Look", "The second colour, where it looks at the sky", 0, 1, 0, S | R | T },
			{ P::Glow, "Glow", "Glow", "Look", "Light of its own", 0, 60, 0, Look, "%.1f" },
			{ P::GlowAt, "GlowAt", "It glows", "Look", "Where", 0, 4, 0, Look, "%.0f", kGlowAt, true },
			{ P::Pulse, "Pulse", "Pulse", "Look", "Its light comes and goes", 0, 4, 0, Look },

			{ P::Detail, "Detail", "Detail", "Detail", "Triangles of this part", 0.05f, 4, 1, Look | K },

			{ P::Collar, "Collar", "Smooth joint", "Growth", "The foot of a branch swells and melts into what it grows on, and so do forks: no ring is seen", 0, 1, 0, S },
			{ P::Pipe, "Pipe", "Pipe model", "Growth", "0 off. 2 to 3: a branch is never thicker than its share of the section of what carries it (the sum of r^n)", 0, 3, 0, S },
			{ P::LightSeek, "LightSeek", "Seeks light", "Growth", "Each shoot shades what is under it: the next ones grow to where there is light, and die where there is none", 0, 1, 0, S },
			{ P::Dead, "Dead", "Dead shoots", "Growth", "How many of them are dry: bare wood that carries nothing", 0, 1, 0, S },

			{ P::Underside, "Underside", "Underside", "Look", "How much its lower face has the underside colour: the grey felt of a holm oak", 0, 1, 0, L },
			{ P::UnderRough, "UnderRough", "Underside roughness", "Look", "", 0, 1, 0.9f, L },

			{ P::Joints, "Joints", "Joint sets", "Relief", "Three families of fractures that cut it into blocks: how deep they are", 0, 1, 0, R },
			{ P::JointSpacing, "JointSpacing", "Joint spacing", "Relief", "Between the fractures of a family, times the rock", 0.08f, 1, 0.3f, R },
			{ P::JointTurn, "JointTurn", "Joint direction", "Relief", "Compass direction of the first family; the second crosses it", 0, 180, 20, R, kDegrees },
			{ P::JointLean, "JointLean", "Joint lean", "Relief", "How far the upright families lean", 0, 60, 8, R, kDegrees },
			{ P::Wear, "Wear", "Edge wear", "Relief", "Sharp edges are rounded away, more where the stone is soft", 0, 1, 0, R },

			{ P::LichenForm, "LichenForm", "Form", "Lichen", "A rosette of lobes, a crust with discs, or a tuft of straps that hangs", 0, 2, 0, K, "%.0f", kLichens, true },
			{ P::Colonies, "Colonies", "Amount", "Lichen", "Colonies in a square meter of what carries them, where the place suits them", 0, 400, 12, K, "%.0f" },
			{ P::Across, "Across", "Size", "Lichen", "Across one colony; for a tuft, how long its straps are (half of it)", 0.005f, 0.3f, 0.06f, K, "%.3f m" },
			{ P::UpperSide, "UpperSide", "Upper side", "Lichen", "How much it keeps to what looks at the sky", 0, 1, 0.3f, K },
			{ P::Compass, "Compass", "Compass side", "Lichen", "How much it keeps to one side: the damp or the sunny one", 0, 1, 0, K },
			{ P::CompassWay, "CompassWay", "Compass angle", "Lichen", "Which side: 0 is +X, 90 is +Z", 0, 360, 0, K, kDegrees },
			{ P::Lowest, "Lowest", "Lowest height", "Lichen", "Under it there is none", 0, 10, 0.3f, K, "%.2f m" },
			{ P::Cups, "Cups", "Cups", "Lichen", "Fruit bodies: little cups and discs", 0, 1, 0.3f, K },
			{ P::Reach, "Reach", "Also on branches", "Lichen", "0 only on what it grows on; more, on the stems that come out of it too", 0, 3, 0, K, "%.0f", {}, true },
			{ P::Shuffle, "Shuffle", "Seed", "Lichen", "Other places and other shapes", 0, 999, 0, K, "%.0f", {}, true },
		};
		static_assert(std::size(kTable) == kParams, "every number has its line");
	}

	std::span<const ParamInfo> Params() { return kTable; }

	const ParamInfo& Info(P id) {
		static const auto byId = [] {
			std::array<const ParamInfo*, kParams> table{};
			for (const ParamInfo& info : kTable) table[static_cast<size_t>(info.Id)] = &info;
			return table;
		}();
		return *byId[static_cast<size_t>(id)];
	}

	const ParamInfo* FindParam(const std::string& key) {
		for (const ParamInfo& info : kTable) if (key == info.Key) return &info;
		return nullptr;
	}

	const char* KindName(Kind kind) {
		constexpr const char* names[] = { "Stem", "Leaf", "Body", "Plate", "Rock", "Crystal", "Model", "Lichen" };
		return names[static_cast<int>(kind)];
	}

	const char* KindHelp(Kind kind) {
		constexpr const char* help[] = {
			"A trunk, a branch, a root, a stalk, a tentacle",
			"A leaf, a blade of grass, a needle, a petal, a membrane",
			"A mushroom cap, a fruit, a bulb, a pod, a cactus",
			"A loose piece of bark, a scale",
			"A boulder, a pebble, a cliff, with its layers, cracks and veins",
			"A crystal, alone or in a cluster",
			"A 3D model of the project: a branch, a mushroom, a nest, a stone you made",
			"Colonies of lichen on what it grows on: rosettes, crusts or hanging tufts. Add it on a trunk, a branch or a rock",
		};
		return help[static_cast<int>(kind)];
	}

	Part MakePart(Kind kind) {
		Part part;
		part.Is = kind;
		part.Name = KindName(kind);
		for (const ParamInfo& info : kTable) part.Set(info.Id, info.Default);
		part.Colors = { glm::vec3(0.16f, 0.105f, 0.065f), glm::vec3(0.09f, 0.13f, 0.035f), glm::vec3(0.42f, 0.27f, 0.14f), glm::vec3(0.25f, 0.75f, 1.0f) };
		switch (kind) {
			case Kind::Stem: break;
			case Kind::Leaf:
				part.Set(P::Length, 0.08f).Set(P::Pattern, Pattern::Leaf).Set(P::Roughness, 0.5f).Set(P::Translucent, 0.45f).Set(P::Angle, 55.0f).Set(P::AngleEnd, 40.0f);
				part.Colors[0] = { 0.075f, 0.16f, 0.028f }; part.Colors[1] = { 0.17f, 0.24f, 0.04f }; part.Colors[2] = { 0.13f, 0.2f, 0.07f };
				break;
			case Kind::Body:
				part.Set(P::Length, 0.1f).Set(P::Width, 0.1f).Set(P::Pattern, Pattern::Flesh).Set(P::Roughness, 0.45f).Set(P::Translucent, 0.2f).Set(P::Angle, 0.0f).Set(P::AngleEnd, 0.0f);
				part.Colors[0] = { 0.45f, 0.08f, 0.04f }; part.Colors[1] = { 0.6f, 0.3f, 0.12f }; part.Colors[2] = { 0.6f, 0.52f, 0.4f };
				break;
			case Kind::Plate:
				part.Set(P::Length, 0.3f).Set(P::Width, 0.14f).Set(P::Radius, 0.3f).Set(P::Thick, 0.35f).Set(P::Angle, 90.0f).Set(P::AngleEnd, 90.0f);
				break;
			case Kind::Rock:
				part.Set(P::Length, 0.7f).Set(P::Width, 1.0f).Set(P::Depth, 0.85f).Set(P::Pattern, Pattern::Stone).Set(P::Roughness, 0.85f).Set(P::Sink, 0.15f).Set(P::Angle, 0.0f).Set(P::AngleEnd, 0.0f);
				part.Colors[0] = { 0.23f, 0.22f, 0.2f }; part.Colors[1] = { 0.1f, 0.13f, 0.04f }; part.Colors[2] = { 0.11f, 0.1f, 0.095f };
				break;
			case Kind::Crystal:
				part.Set(P::Length, 0.3f).Set(P::Radius, 0.05f).Set(P::Pattern, Pattern::Crystal).Set(P::Roughness, 0.08f).Set(P::Translucent, 0.75f).Set(P::Sink, 0.12f).Set(P::Angle, 5.0f).Set(P::AngleEnd, 50.0f);
				part.Colors[0] = { 0.86f, 0.9f, 0.95f }; part.Colors[1] = { 0.75f, 0.78f, 0.82f }; part.Colors[2] = { 0.95f, 0.95f, 0.95f };
				break;
			case Kind::Model: part.Set(P::Angle, 0.0f).Set(P::AngleEnd, 0.0f); break;
			case Kind::Lichen:
				part.Set(P::Pattern, Pattern::Lichen).Set(P::Roughness, 0.9f).Set(P::SizeVary, 0.4f).Set(P::Translucent, 0.0f);
				// (upper face, cups and discs, underside)
				part.Colors[0] = { 0.4f, 0.47f, 0.19f }; part.Colors[1] = { 0.12f, 0.07f, 0.03f }; part.Colors[2] = { 0.2f, 0.18f, 0.13f };
				break;
			default: break;
		}
		return part;
	}

}
