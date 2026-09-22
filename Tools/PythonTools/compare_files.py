# Function for comparing two files.
import os
import argparse
import collections
import copy
import difflib
import json
import logging
import pandas as pd
try: # Maintain backward compatibility with older versions of datacompy.
    from datacompy import PandasCompare as Compare
except ImportError:
    try:
        from datacompy import Compare
    except ImportError:
        from datacompy.core import Compare
import re
import tempfile
import jsondiff
from lxml import etree
from xmldiff import main, formatting
from pathlib import Path


def compare_todaysmarketcalibration(name, file_1, file_2, config=None):

    logger = logging.getLogger(__name__)

    # Attempt to load the two files into DataFrames.
    success, df_1, df_2 = load_files_df(name, file_1, file_2, config)

    if not success:
        return False

    if "ResultType" not in df_1.columns:
        logger.warning("Expected column 'ResultType' is not in file %s.", file_1)
        return False

    if "ResultType" not in df_2.columns:
        logger.warning("Expected column 'ResultType' is not in file %s.", file_2)
        return False

    # Partition the DataFrames on ResultType column e.g. "string" -> DataFrame, "double" -> DataFrame, etc.
    grouped_dfs_1 = {k: v for k, v in df_1.groupby("ResultType")}
    grouped_dfs_2 = {k: v for k, v in df_2.groupby("ResultType")}

    # Check that same set of "ResultType" groups are present in both.
    group_types_1 = set(grouped_dfs_1)
    group_types_2 = set(grouped_dfs_2)
    if group_types_1 != group_types_2:
        logger.warning("Files %s and %s have different sets of 'ResultType' fields.", file_1, file_2)
        logger.warning("Set of 'ResultType' fields in %s but not in %s: %s.",
                       file_1, file_2, group_types_1 - group_types_2)
        logger.warning("Set of 'ResultType' fields in %s but not in %s: %s.",
                       file_2, file_1, group_types_2 - group_types_1)
        return False

    # For the rows that have 'ResultType' double, convert ResultValue to float64 to avoid things like -0 != 0 and also
    # so that the config tolerances are taken into account in the DataFrame comparison below.
    if "double" in group_types_1:
        grouped_dfs_1["double"]["ResultValue"] = pd.to_numeric(grouped_dfs_1["double"]["ResultValue"], errors="coerce")
        grouped_dfs_2["double"]["ResultValue"] = pd.to_numeric(grouped_dfs_2["double"]["ResultValue"], errors="coerce")

    # Now compare the DataFrames for each group separately.
    all_match = True
    for result_type in grouped_dfs_1:
        sub_df_1 = grouped_dfs_1[result_type]
        sub_df_2 = grouped_dfs_2[result_type]
        sub_file_1 = f"{file_1} [{result_type}]"
        sub_file_2 = f"{file_2} [{result_type}]"
        all_match = all_match and compare_dfs(name, sub_file_1, sub_file_2, sub_df_1, sub_df_2, config)

    return all_match

# Dictionary that allows for custom comparisons for certain file names.
special_comparators = {
    "todaysmarketcalibration.csv": compare_todaysmarketcalibration
}

def is_float(num: str):
    if isinstance(num, (int, float)):
        return True
    else:
        return num.replace(".", "").replace("-", "").isnumeric()


def get_config(config, filename) -> dict | None:
    # Check if config has a configuration for filename_1 or filename_2
    stem, ext = os.path.splitext(filename)
    config_type = ext.replace('.', '')

    config_type_settings = f'{config_type}_settings'
    if config_type_settings in config and 'files' in config[config_type_settings]:
        for key in config[config_type_settings]['files']:
            if re.match(key, filename):
                return {
                    'config': config[f'{config_type}_settings']['files'][key],
                    'type': config_type
                }

    return None


def normalize_negative_zero_df(df):
    """Normalize negative zero values in a DataFrame.

    For numeric columns, replace -0.0 with 0.0.
    For string/object columns, replace patterns like '-0.0000' with '0.0000'.
    """
    for col in df.columns:
        if pd.api.types.is_numeric_dtype(df[col]):
            df[col] = df[col].apply(lambda x: 0.0 if isinstance(x, float) and x == 0.0 else x)
        elif pd.api.types.is_string_dtype(df[col]):
            df[col] = df[col].apply(lambda x: re.sub(r'^-0(\.0+)$', r'0\1', x) if isinstance(x, str) else x)
    return df


def create_df(file, col_types=None):
    # Read csv or json file into a Dataframe.

    logger = logging.getLogger(__name__)

    logger.debug('Start creating DataFrame from file %s.', file)

    _, filename = os.path.split(file)
    _, file_extension = os.path.splitext(file)

    if file_extension == '.csv' or file_extension == '.txt':
        logger.debug('Creating DataFrame from csv file %s.', file)
        return pd.read_csv(file, dtype=col_types, quotechar='"', quoting=2, escapechar='\\')
    else:
        logger.warning('File %s is neither a csv nor a json file so cannot create DataFrame.', file)
        return None

    logger.debug('Finished creating DataFrame from file %s.', file)


def create_json(file: str) -> dict:
    # Read json file into a dict.

    logger = logging.getLogger(__name__)

    logger.debug('Start creating dict from file %s.', file)

    obj = None
    with open(file, 'r') as json_file:
        try:
            obj = json.load(json_file)
            if isinstance(obj, dict):
                obj = [obj]
        except:
            pass

    if obj is None:
        with open(file, 'r') as json_file:
            try:
                obj = [json.loads(l) for l in json_file.readlines()]
            except:
                logger.warning('JSON file %s could not be loaded into dict.', file)

    return obj


def compare_files(file_1, file_2, name, config: dict = None) -> bool:
    logger = logging.getLogger(__name__)

    logger.info('%s: Start comparing file %s against %s', name, file_1, file_2)

    # Check that both file paths actually exist.
    for file in [file_1, file_2]:
        if not os.path.isfile(file):
            logger.warning('The file path %s does not exist.', file)
            return False


    # Attempt to get the csv comparison configuration to use for the given filenames.
    comp_config = None
    _, filename_1 = os.path.split(file_1)
    _, filename_2 = os.path.split(file_2)
    if config:
        comp_config = get_config(config, filename_1)

    # If the file extension is csv, enforce the use of a comparison configuration.
    # Otherwise, proceed with direct comparison.
    _, ext_1 = os.path.splitext(file_1)
    _, ext_2 = os.path.splitext(file_2)

    if comp_config is None:
        if filename_1 in special_comparators:
            result = special_comparators[filename_1](name, file_1, file_2)
        elif ext_1 == '.csv' and ext_2 == '.csv':
            # compare csv without a comparison config
            result = compare_files_df(name, file_1, file_2)
        elif ext_1 == '.xml' and ext_2 == '.xml':
            result = compare_files_xml(name, file_1, file_2)
        else:
            # If there was no configuration then fall back to a straight file comparison.
            result = compare_files_direct(name, file_1, file_2)
    else:
        config_type = comp_config.get('type')
        if config_type == 'csv':
            # If there was a configuration, use it for the comparison.
            if filename_1 in special_comparators:
                result = special_comparators[filename_1](name, file_1, file_2, comp_config.get('config'))
            else:
                result = compare_files_df(name, file_1, file_2, comp_config.get('config'))
        elif config_type == 'json':
            if filename_1 in special_comparators:
                result = special_comparators[filename_1](name, file_1, file_2, comp_config.get('config'))
            else:
                result = compare_files_json(name, file_1, file_2, comp_config.get('config'))
        else:
            logger.info('%s: Unrecognized config_type %s comparing file %s against %s.',
                        name, config_type, file_1, file_2)
            result = False

    logger.info('%s: Finished comparing file %s against %s: %s.', name, file_1, file_2, result)

    return result


def load_files_df(name, file_1, file_2, config=None):
    # Load files into dataframes.

    logger = logging.getLogger(__name__)

    logger.debug('%s: Start loading file %s and %s into DataFrame.', name, file_1, file_2)

    # We can force the type of specific columns here.
    col_types = None
    if config is not None and 'col_types' in config:
        col_types = config['col_types']

    # Read the files in to dataframes
    df_1 = create_df(file_1, col_types)
    df_2 = create_df(file_2, col_types)

    # Check that a DataFrame could be created for each.
    success = True
    if df_1 is None:
        logger.warning('A DataFrame could not be created from the file %s.', file_1)
        success = False

    if df_2 is None:
        logger.warning('A DataFrame could not be created from the file %s.', file_2)
        success = False

    logger.debug('%s: Finished loading file %s and %s into DataFrame.', name, file_1, file_2)

    return success, df_1, df_2

def compare_files_df(name, file_1, file_2, config=None):
    # Compare files using dataframes and a configuration.

    logger = logging.getLogger(__name__)

    logger.debug('%s: Start comparing file %s against %s using configuration.', name, file_1, file_2)

    # Attempt to load the two files into DataFrames.
    success, df_1, df_2 = load_files_df(name, file_1, file_2, config)

    # If DataFrames could not be loaded for each, we return False early for the comparison.
    if not success:
        return False

    return compare_dfs(name, file_1, file_2, df_1, df_2, config)


def compare_dfs(name, file_1, file_2, df_1, df_2, config=None):

    logger = logging.getLogger(__name__)

    # Normalize negative zeros (-0.0 -> 0.0, "-0.0000" -> "0.0000") in both DataFrames.
    df_1 = normalize_negative_zero_df(df_1)
    df_2 = normalize_negative_zero_df(df_2)

    # In most cases, the header column in our csv files starts with a #. Remove it here if necessary.
    for df in [df_1, df_2]:
        first_col_name = df.columns[0]
        if first_col_name.startswith('#'):
            df.rename(columns={first_col_name: first_col_name[1:]}, inplace=True)

    # If we are asked to rename columns, try to do it here.
    if config is not None and 'rename_cols' in config:
        logger.debug('Applying column renaming, %s, to both DataFrames', str(config['rename_cols']))
        for idx, df in enumerate([df_1, df_2]):
            df.rename(columns=config['rename_cols'], inplace=True)

    # Possibly drop some rows where specified column values are not above the threshold.
    if config is not None and 'drop_rows' in config:

        criteria_cols = config['drop_rows']['cols']
        threshold = config['drop_rows']['threshold']

        for idx, df in enumerate([df_1, df_2]):
            if not all([elem in df.columns for elem in criteria_cols]):
                logger.warning('The columns, %s, in Dataframe %d do not contain all the drop_rows columns, %s.',
                               str(list(df.columns.values)), idx + 1, str(criteria_cols))
                return False

        df_1 = df_1[pd.DataFrame(abs(df_1[criteria_cols]) > threshold).all(axis=1)]
        df_2 = df_2[pd.DataFrame(abs(df_2[criteria_cols]) > threshold).all(axis=1)]

    # We must know the key(s) on which the comparison is to be performed.
    if config is not None and 'keys' not in config:
        logger.warning('The comparison configuration must contain a keys field.')
        return False

    # Get the keys and do some checks.
    keys = config['keys'] if config is not None else list(set(list(df_1.columns) + list(df_2.columns)))

    # Check keys are not empty
    if not keys or any([elem == '' for elem in keys]):
        logger.warning('The list of keys, %s, must be non-empty and each key must be a non-empty string.', str(keys))
        return False

    # Check that keys contain no duplicates
    dup_keys = [elem for elem, count in collections.Counter(keys).items() if count > 1]
    if dup_keys:
        logger.warning('The keys, %s, contain duplicates, %s.', str(keys), str(dup_keys))
        return False

    # Check that all keys are in each DataFrame
    for idx, df in enumerate([df_1, df_2]):
        if not all([elem in df.columns for elem in keys]):
            logger.warning('The columns, %s, in Dataframe %d do not contain all the keys, %s.',
                           str(list(df.columns.values)), idx + 1, str(keys))
            return False

    # We check for columns that would be used as keys but are not always necessary, 
    # e.g. netting set details, collect_regulations, post_regulations
    if config is not None and 'optional_keys' in config:
        optional_keys = config['optional_keys']

        # Check that optional keys are non-empty strings
        if any([elem == '' for elem in optional_keys]):
            logger.warning('The list of optional keys, %s, must be non-empty and each key must be a non-empty string.', str(keys))
            return False

        # Check that optional keys contain no duplicates (within itself or with keys)
        combined_keys = keys + optional_keys
        dup_keys = [elem for elem, count in collections.Counter(combined_keys).items() if count > 1]
        if dup_keys:
            logger.warning('The keys, %s, contain duplicates, %s.', str(combined_keys), str(dup_keys))
            return False

        # For each optional key, check whether it is found in each DataFrame. If so, add it to the keys.
        missing_okeys = []
        for okey in optional_keys:
            if okey in df_1.columns and okey in df_2.columns:
                keys = keys + [okey]
            elif (okey in df_1.columns and not okey in df_2.columns) or (okey not in df_1.columns and okey in df_2.columns):
                missing_okeys.append(okey)

        # Check that each optional key either exists in both DataFrames, or is missing in both. Otherwise, we fail the test.
        if missing_okeys:
            logger.warning('The keys, %s, are in one Dataframe but not the other.', str(missing_okeys))
            return False


    # If we are told to use only certain columns, drop the others in each DataFrame. We first check that both
    # DataFrames have all of the explicitly listed columns to use.
    if config is not None and 'use_cols' in config:

        use_cols = copy.deepcopy(config['use_cols'])
        logger.debug('We will only use the columns, %s, in the comparison.', str(use_cols))
        use_cols += keys

        # Check that all of the requested columns are in the DataFrames.
        for idx, df in enumerate([df_1, df_2]):
            if not all([elem in df.columns for elem in use_cols]):
                logger.warning('The columns, %s, in Dataframe %d do not contain all the named columns, %s.',
                               str(list(df.columns.values)), idx + 1, str(use_cols))
                return False

        if 'optional_cols' in config:
            optional_cols = copy.deepcopy(config['optional_cols'])
            logger.debug('Optional columns found: %s', str (optional_cols))

            # Check that each optional col either exists in both DataFrames, or is missing in both. Otherwise, we fail the test
            # if require_equal_optional_cols is true (or not given)
            missing_ocols = []
            for col in optional_cols:
                if (col in df_1.columns and col not in df_2.columns) or (col not in df_1.columns and col in df_2.columns):
                    missing_ocols.append(col)
            if missing_ocols:
                logger.warning('The columns, %s, are in one Dataframe but not the other.', str(missing_ocols))
                if 'require_equal_optional_cols' in config:
                    if config['require_equal_optional_cols']:
                        logger.warning('Failing test, because require_equal_optional_cols is true')
                        return False
                    else:
                        logger.warning('Ignore unequal optional cols, because require_equal_optional_cols is false')
                else:
                    logger.warning('Failing test, because require_equal_optional_cols is not given, defaults to true')
                    return False

            # For each optional col, check whether it is found in each DataFrame. If so, add it.
            for col in optional_cols:
                if col in df_1.columns and col in df_2.columns :
                    logger.debug('Adding optional column %s to list of columns for comparison', col)
                    if col in use_cols:
                        logger.warning('Cannot add optional column %s as it is already in the list of columns for comparison.', col)
                    else:
                        use_cols.append(col)

        # Use only the requested columns.
        df_1 = df_1[use_cols]
        df_2 = df_2[use_cols]

    # Flag that will store the ultimate result i.e. True if the files are considered a match and False otherwise.
    is_match = True

    # Certain groups of columns may need special tolerances for their comparison. Deal with them first.
    cols_compared = set()
    if config is not None and 'column_settings' in config:

        for col_group_config in config['column_settings']:

            names = col_group_config['names'].copy()

            if not names:
                logger.debug('No column names provided. Use joint columns from both files except keys')
                names = [s for s in list(set(list(df_1.columns) + list(df_2.columns))) if s not in keys]

            logger.info('Performing comparison of files for column names: %s.', str(names))

            # Check that keys contain no duplicates
            dup_names = [elem for elem, count in collections.Counter(names).items() if count > 1]
            if dup_names:
                logger.warning('The names, %s, contain duplicates, %s.', str(names), str(dup_names))
                logger.info('Skipping comparison for this group of names and marking files as different.')
                is_match = False
                continue

            # Check that none of the keys appear in names.
            if any([elem in keys for elem in names]):
                logger.warning('The names, %s, contain some of the keys, %s.', str(names), str(keys))
                logger.info('Skipping comparison for this group of names and marking files as different.')
                is_match = False
                continue

            # Check that all of the names are in each DataFrame, with the exception of optional columns
            optional_cols = config['optional_cols'] if 'optional_cols' in config else []
            required_names = [name for name in names if name not in optional_cols]

            all_names = True
            for idx, df in enumerate([df_1, df_2]):
                if not all([elem in df.columns for elem in required_names]):
                    logger.warning('The column names, %s, in Dataframe %d do not contain all the names, %s.',
                                   str(list(df.columns.values)), idx + 1, str(names))
                    all_names = False
                    break

            if not all_names:
                logger.info('Skipping comparison for this group of names and marking files as different.')
                is_match = False
                continue

            # We will compare this subset of columns using the provided tolerances.
            col_names = keys + required_names

            optional_names = [name for name in names if name in optional_cols]
            for optional_name in optional_names:
                if optional_name in df_1.columns and optional_name in df_2.columns:
                    col_names.append(optional_name)

            # If no (required) use_cols were provided in "names" and all the names were optional_cols
            # that were not present in both dataframes, then we continue to the next column_settings,
            # since this means that there are no columns that we can compare on.
            if len(keys) == len(col_names):
                continue

            # Add to the columns that we have already compared.
            cols_compared.update([name for name in col_names if name not in keys])

            abs_tol = 0.0
            if 'abs_tol' in col_group_config and col_group_config['abs_tol'] is not None:
                abs_tol = col_group_config['abs_tol']

            rel_tol = 0.0
            if 'rel_tol' in col_group_config and col_group_config['rel_tol'] is not None:
                rel_tol = col_group_config['rel_tol']

            sub_df_1 = df_1[col_names].copy(deep=True)
            sub_df_2 = df_2[col_names].copy(deep=True)

            if sub_df_1.empty and sub_df_2.empty:
                if not names:
                    logger.warning('The columns, %s, in the files are both empty.', str(names))
                else:
                    logger.warning('The dataframes are empty.')
                break

            comp = Compare(sub_df_1, sub_df_2, join_columns=keys, abs_tol=abs_tol, rel_tol=rel_tol,
                           df1_name='expected', df2_name='calculated')

            if comp.matches():
                logger.debug('The columns, %s, in the files match.', str(names))
            else:
                logger.warning('The columns, %s, in the files do not match, %s, %s, %s', str(names), name, file_1, file_2)
                is_match = False
                logger.warning(comp.report())

    # Get the remaining columns that have not been compared.
    rem_cols_1 = [col for col in df_1.columns if col not in cols_compared]
    rem_cols_2 = [col for col in df_2.columns if col not in cols_compared]
    sub_df_1 = df_1[rem_cols_1].copy(deep=True)
    sub_df_2 = df_2[rem_cols_2].copy(deep=True)
    logger.debug('The remaining columns in the first file are: %s.', str(rem_cols_1))
    logger.debug('The remaining columns in the second file are: %s.', str(rem_cols_2))

    if sub_df_1.empty and sub_df_2.empty:
        logger.warning('The dataframes are empty.')
        return True

    comp = Compare(sub_df_1, sub_df_2, join_columns=keys, df1_name='expected', df2_name='calculated')

    if comp.all_columns_match() and comp.matches():
        logger.debug('The remaining columns in the files match.', )
    else:
        logger.warning('The remaining columns in the files do not match:')
        is_match = False
        logger.warning(comp.report())

    logger.debug('%s: Finished comparing file %s against %s using configuration: %s.', name, file_1, file_2, is_match)

    return is_match


def normalize_negative_zero(line):
    """Replace negative zero values like -0.0000 with their positive counterpart 0.0000."""
    return re.sub(r'-0(\.0+)\b', r'0\1', line)


def compare_files_direct(name, file_1, file_2):
    # Check that the contents of the two files are identical.

    logger = logging.getLogger(__name__)

    logger.debug('%s: Comparing file %s directly against %s', name, file_1, file_2)

    with open(file_1, 'r') as f1, open(file_2, 'r') as f2:
        s1 = [normalize_negative_zero(line) for line in f1.readlines()]
        s2 = [normalize_negative_zero(line) for line in f2.readlines()]
        s1.sort()
        s2.sort()
        diff = difflib.unified_diff(s1, s2, fromfile=file_1, tofile=file_2)
        match = True
        for line in diff:
            match = False
            logger.warning(line.rstrip('\n'))

    return match

def normalize_negative_zero_xml(tree):
    """Normalize negative zero values in XML element text and tail."""
    for elem in tree.iter():
        if elem.text and re.match(r'^-0(\.0+)$', elem.text.strip()):
            elem.text = re.sub(r'-0(\.0+)', r'0\1', elem.text)
        if elem.tail and re.match(r'^-0(\.0+)$', elem.tail.strip()):
            elem.tail = re.sub(r'-0(\.0+)', r'0\1', elem.tail)


def compare_files_xml(name, file_1, file_2):
    logger = logging.getLogger(__name__)
    logger.debug('%s: Comparing file %s against %s using xml diff', name, file_1, file_2)

    # Parse and normalize negative zeros in both XML files
    tree_1 = etree.parse(file_1)
    tree_2 = etree.parse(file_2)
    normalize_negative_zero_xml(tree_1.getroot())
    normalize_negative_zero_xml(tree_2.getroot())

    # Write normalized XML to temp files for comparison
    with tempfile.NamedTemporaryFile(suffix='.xml', delete=False, mode='wb') as tmp_1, \
         tempfile.NamedTemporaryFile(suffix='.xml', delete=False, mode='wb') as tmp_2:
        tree_1.write(tmp_1, xml_declaration=True, encoding='utf-8')
        tree_2.write(tmp_2, xml_declaration=True, encoding='utf-8')
        tmp_1_path = tmp_1.name
        tmp_2_path = tmp_2.name

    try:
        diff = main.diff_files(tmp_1_path, tmp_2_path, formatter=formatting.DiffFormatter())
    finally:
        os.unlink(tmp_1_path)
        os.unlink(tmp_2_path)

    if len(diff) > 0:
        logger.warning(f"XML diff ({name}.{Path(file_1).name}):\n{diff}")
        return False
    else:
        return True

def compare_files_json(name, file_1, file_2, config) -> bool:
    # Compare JSON files using configuration.
    logger = logging.getLogger(__name__)

    logger.debug('%s: Start comparing JSON file %s against %s using configuration.', name, file_1, file_2)

    # Read the files in to dataframes
    json_1 = create_json(file_1)
    json_2 = create_json(file_2)

    # Check that a dict could be created for each.
    if json_1 is None:
        logger.warning('A dict could not be created from the JSON file %s.', file_1)
        return False

    if json_2 is None:
        logger.warning('A dict could not be created from the JSON file %s.', file_2)
        return False

    # Now compare the two files
    json_diff = jsondiff.diff(json_1, json_2, syntax='symmetric', marshal=True)

    # Filter out differences that can be ignored, or are within tolerances
    validate_json_diff(json_1, json_2, json_diff, config, '')

    if json_diff:
        if isinstance(json_diff, dict):
            for key, value in json_diff.items():
                logger.warning(f"JSON diff '{key}': {value}")
        else:
            logger.warning(f"JSON diff: {json_diff}")
        return False
    else:
        return True

# Modifies jsondif.diff output so that 'ignoreable' diffs and diffs within tolerance/s are removed
def validate_json_diff(json_1, json_2, json_diff: dict, config: dict, path: str) -> None:
    logger = logging.getLogger(__name__)

    if not json_diff:
        return

    if not isinstance(json_diff, dict):
        logger.warning("json_diff must be a dict")
        return

    # If the diff obj is a set of diffs between two arrays (denoted by dict with int keys)
    if all([isinstance(k, int) for k in json_diff.keys()]):
        for diff in json_diff.values():
            validate_json_diff(json_1, json_2, diff, config, path)

    # If the diff obj is a dict of diffs between two objects
    else:
        # Remove diffs on keys that are set to be ignored
        ignore_keys = config.get('ignore_keys', [])
        for k in ignore_keys:
            if not k.startswith(path):
                continue
            key_to_check = k.replace(path, '')
            if key_to_check in json_diff:
                del json_diff[key_to_check]

        for key, diff in json_diff.items():
            # Insertions (key="$insert") and deletions (key="$delete") should count as a test failure
            if isinstance(key, str) and "$" in key:
                continue

            if isinstance(diff, dict):
                new_path = ((path + str(key)) if path else str(key)) + '/'
                validate_json_diff(json_1, json_2, diff, config, new_path)

            else:
                # At this point, we expect diff to be a list
                if not isinstance(diff, list):
                    logger.warning(f"diff has invalid type: {type(diff)=}")
                    logger.warning(f"{diff=}")
                    continue
                # with 2 elements
                if not (len(diff) == 2):
                    logger.warning(f"diff has invalid length: {len(diff)=}")

                settings = config.get('settings')
                if settings:
                    for s in settings:
                        names = s.get('names')
                        abs_tol = s.get('abs_tol') or 0
                        rel_tol = s.get('rel_tol') or 0

                        # Number diffs
                        for n in names:
                            if not n.startswith(path):
                                continue

                            name_to_check = n.replace(path, '')
                            if key == name_to_check:
                                val_1 = diff[0]
                                val_2 = diff[1]
                                if type(val_1) != type(val_2):
                                    break
                                elif is_float(val_1) or isinstance(val_1, (float, int)):
                                    # Apply both abs_tol and rel_tol -> Pass if one of these passes
                                    val_1 = float(val_1)
                                    val_2 = float(val_2)
                                    abs_diff = abs(val_1 - val_2)
                                    abs_check = abs_diff <= abs_tol
                                    rel_check = abs_diff <= min(abs(val_1 * rel_tol), abs(val_2 * rel_tol))
                                    if abs_check or rel_check:
                                        diff.clear()

                # Fallback comparison in the case of JSON array diffs due to differently ordering.
                if diff:
                    keys = config.get("keys")
                    if keys is not None and path in keys:
                        # Only compare on columns defined in "settings"
                        names_to_check = [n.replace(path, '') for n in names if n.startswith(path)]

                        logger.warning(f"jsondiff list comparison failed for {path=}. Falling back to datacompy.core.Compare()")
                        path_tokens = [tok for tok in path.split('/') if tok]

                        # Get the original JSON objs
                        json_1_ptr = json_1
                        json_2_ptr = json_2

                        # Get the list/array within the JSON objs that failed the comparison
                        if path_tokens:
                            json_1_ptr = json_1_ptr[0]
                            json_2_ptr = json_2_ptr[0]
                            for pt in path_tokens:
                                json_1_ptr = json_1_ptr[pt]
                                json_2_ptr = json_2_ptr[pt]

                        # Convert these lists (we are implicitly assuming they are lists) to DataFrame for datacompy comparison, similar to the CSV reports
                        json_1_df = pd.DataFrame(json_1_ptr)
                        json_2_df = pd.DataFrame(json_2_ptr)

                        # Convert numeric-looking string columns to float so that
                        # abs_tol / rel_tol are applied by datacompy (it only
                        # applies tolerances to numeric columns).
                        for df in [json_1_df, json_2_df]:
                            for col in df.columns:
                                if df[col].dtype == object:
                                    try:
                                        df[col] = pd.to_numeric(df[col])
                                    except (ValueError, TypeError):
                                        pass

                        # Run comparison
                        comp = Compare(json_1_df, json_2_df, join_columns=keys[path], abs_tol=abs_tol, rel_tol=rel_tol,
                               df1_name='expected', df2_name='calculated')

                        if comp.matches():
                            diff.clear()
                        else:
                            print(json_1_df)
                            print(json_2_df)
                            logger.warning("Fallback comparison failed.")
                            logger.warning(comp.report())

    # For the diffs that are now empty, we can remove them from the dict
    diffs_to_ignore = []
    for key, diff in json_diff.items():
        if not diff:
            diffs_to_ignore.append(key)
    for idx in diffs_to_ignore:
        del json_diff[idx]


if __name__ == "__main__":
    # Parse input parameters
    parser = argparse.ArgumentParser(description='Compare two input files')
    parser.add_argument('--file_1', help='First file in comparison', required=True)
    parser.add_argument('--file_2', help='Second file in comparison', required=True)
    parser.add_argument('--config', help='Path to comparison configuration file', default='comparison_config.json')
    args = parser.parse_args()

    # Read in the comparison configuration
    with open(args.config, 'r') as f:
        comparison_config = json.load(f)

    main_logger = logging.getLogger(__name__)
    main_logger.info('Start comparison of files.')
    main_result = compare_files(args.file_1, args.file_2, "test", comparison_config)
    main_logger.info('Finished comparison of files: %s.', main_result)
