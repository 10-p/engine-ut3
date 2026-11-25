/*=============================================================================
	UT3ContentDonors.h: content a game folder has only inside another build's cooked script packages.

	A cooked game keeps the content its script uses (sounds, meshes, interface art) as forced exports inside its
	cooked script packages, under the names of the packages they came from (A_Pickups, WP_ShockRifle, ...), which
	the folder then has no file of. Another build's script that refers to the same packages finds nothing: the UT3
	demo's folder with the engine's own script, whose script it cannot run (docs/porting/analysis/demo.md).

	A content donor is such a cooked script package, put beside the engine's script under a name of its own. When
	an import names a top-level package that has no file, and a donor holds that package as forced exports, the
	import is taken from the donor: its forced exports are created by the donor's own linker, as they would be
	from the game the donor came from. Whatever of the donor's own objects they refer to (its classes, their
	defaults and templates) is the same object of the script package the donor stands for, as it is loaded.

	Donors are named in the engine ini, and nothing is done without one:

		[ContentDonors]
		+Donor=(File=UTGameDemo,Package=UTGame)

	File is the donor's package name (its file in a content path), Package the script package its own objects are
	taken from.
=============================================================================*/

#ifndef _INC_UT3CONTENTDONORS
#define _INC_UT3CONTENTDONORS

/**
 * The donor holding a top-level package that has no file, opened the first time one is asked for.
 * @param PackageName - the package an import names
 * @param OutExportIndex - the donor's forced export of that package
 * @return the donor's linker, or NULL: no donor holds it, or no donor is named
 */
class ULinkerLoad* UT3FindContentDonor( FName PackageName, INT& OutExportIndex );

/** How many donors are open: none in a game whose ini names none. */
extern INT GUT3NumContentDonors;

/** Whether a linker is a donor's. */
UBOOL UT3IsContentDonor( const class ULinkerLoad* Linker );

/**
 * One of a donor's own objects (not a forced export): the object of the same path in the script package the donor
 * stands for, or NULL with a warning when that has none.
 */
UObject* UT3ContentDonorStandIn( class ULinkerLoad* Donor, INT ExportIndex );

#endif
